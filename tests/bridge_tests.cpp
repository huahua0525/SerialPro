#include "transport/bridge.h"
#include "storage/journal.h"
#include <QtTest>
#include <QNetworkDatagram>

class Wire : public QIODevice {
public:
    QByteArray input, output;
    Wire() { open(ReadWrite | Unbuffered); }
    bool isSequential() const override { return true; }
    void inject(QByteArray b) { input += b; emit readyRead(); }
    qint64 readData(char *p, qint64 size) override {
        auto n = qMin(size, qint64(input.size()));
        memcpy(p, input.constData(), n);
        input.remove(0,n);
        return n;
    }
    qint64 writeData(const char *p, qint64 size) override {
        output.append(p,size);
        return size;
    }
};

class Tests : public QObject {
    Q_OBJECT
private slots:
    void framing() {
        Framer f;
        QList<QByteArray> frames;
        connect(&f,&Framer::packet,this,[&](QByteArray b){ frames << b; });
        f.feed("now");
        f.configure(Framer::Delimiter,0,0,"\r\n");
        f.feed("a\r");
        f.feed("\nb\r\nc");
        f.configure(Framer::Length,20,3,{});
        f.feed("abcd");
        QTRY_COMPARE(frames.size(),6);
        f.configure(Framer::Idle,20,0,{});
        f.feed("x");
        f.feed("y");
        QTRY_COMPARE(frames.size(),7);
        QCOMPARE(frames,QList<QByteArray>({"now","a\r\n","b\r\n","c","abc","d","xy"}));
    }
    void markers() {
        Framer f;
        QList<QByteArray> frames;
        QByteArray raw;
        connect(&f,&Framer::packet,this,[&](QByteArray b){ frames << b; });
        connect(&f,&Framer::unframed,this,[&](QByteArray b){ raw += b; });
        f.configure(Framer::Markers,0,0,"END","ABC");
        f.feed("junkA");
        f.feed("AB");
        f.feed("CpayloadE");
        f.feed("NDABCENDgarbageABCABCE");
        f.feed("NDABCincomplete");
        QCOMPARE(frames,QList<QByteArray>({"ABCpayloadEND","ABCEND","ABCABCEND"}));
        QCOMPARE(raw,"junkAgarbage");
        f.configure(Framer::Markers,20,0,"##","##");
        QCOMPARE(raw,"junkAgarbageABCincomplete");
        f.feed("####");
        QCOMPARE(frames.last(),"####");
        f.feed("##timeout");
        QTRY_VERIFY(raw.endsWith("##timeout"));
        f.feed("##next##");
        QCOMPARE(frames.last(),"##next##");
    }
    void server() {
        Wire wire;
        Bridge b(&wire);
        Route r;
        r.mode = Route::Server;
        Port primary;
        primary.name = "COM201";
        b.start(primary,r,true);
        QSignalSpy events(&b,&Bridge::traffic);
        QTcpSocket a,c;
        for (auto socket : {&a,&c}) {
            socket->connectToHost(QHostAddress::LocalHost,b.localPort());
            QTRY_COMPARE(socket->state(),QAbstractSocket::ConnectedState);
            socket->write("hi");
        }
        QTRY_COMPARE(wire.output,"hihi");
        wire.inject(QByteArray::fromHex("00ff"));
        for (auto socket : {&a,&c}) {
            QTRY_COMPARE(socket->bytesAvailable(),2);
            QCOMPARE(socket->readAll().toHex(),"00ff");
            auto endpoint = QString("TCP 127.0.0.1:%1").arg(socket->localPort());
            QVERIFY(events.contains({QString("IN"),QByteArray("hi"),endpoint}));
            QVERIFY(events.contains({QString("OUT"),QByteArray::fromHex("00ff"),endpoint}));
            QVERIFY(events.contains({QString("TX"),QByteArray("hi"),QString("COM201")}));
            QVERIFY(events.contains({QString("RX"),QByteArray::fromHex("00ff"),QString("COM201")}));

        }
        b.stop();
    }
    void clientReconnect() {
        Wire wire;
        Bridge b(&wire);
        QTcpServer s;
        QVERIFY(s.listen(QHostAddress::LocalHost));
        Route r;
        r.mode = Route::Client;
        r.host = "127.0.0.1";
        r.remote = s.serverPort();
        b.start({},r,true);
        QSignalSpy events(&b,&Bridge::traffic);
        for (int i=1; i<=2; ++i) {
            events.clear();
            QTRY_VERIFY(s.hasPendingConnections());
            auto socket = s.nextPendingConnection();
            socket->write("x");
            QTRY_COMPARE(wire.output.size(),i);
            wire.inject("abc");
            QTRY_COMPARE(socket->bytesAvailable(),3);
            QCOMPARE(socket->readAll(),"abc");
            QCOMPARE(events.first().at(2).toString(),QString("TCP 127.0.0.1:%1").arg(s.serverPort()));
            QCOMPARE(events.last().at(2),events.first().at(2));
            socket->abort();
        }
        b.stop();
        QTest::qWait(1700);
        QVERIFY(!s.hasPendingConnections());
    }
    void udp() {
        Wire wire;
        Bridge b(&wire);
        QUdpSocket s, other;
        QVERIFY(s.bind(QHostAddress(QHostAddress::LocalHost),0));
        Route r;
        r.mode = Route::Udp;
        r.host = "127.0.0.1";
        r.remote = s.localPort();
        b.start({},r,true);
        QSignalSpy datagrams(&b,&Bridge::traffic);
        other.writeDatagram("bad",QHostAddress::LocalHost,b.localPort());
        s.writeDatagram("ok",QHostAddress::LocalHost,b.localPort());
        QTRY_COMPARE(wire.output,"ok");
        wire.inject("test");
        QTRY_VERIFY(s.hasPendingDatagrams());
        QCOMPARE(s.receiveDatagram().data(),"test");
        QCOMPARE(datagrams.first().at(2).toString(),QString("UDP 127.0.0.1:%1").arg(s.localPort()));
        QCOMPARE(datagrams.last().at(2),datagrams.first().at(2));
        b.framer.configure(Framer::Markers,0,0,"$","@");
        QSignalSpy traffic(&b,&Bridge::traffic);
        wire.inject("junk@a");
        wire.inject("$@b$@half");
        b.framer.flush();
        QTRY_VERIFY(s.hasPendingDatagrams());
        QCOMPARE(s.receiveDatagram().data(),"@a$");
        QTRY_VERIFY(s.hasPendingDatagrams());
        QCOMPARE(s.receiveDatagram().data(),"@b$");
        QVERIFY(!s.hasPendingDatagrams());
        QCOMPARE(traffic.size(),6);
        QCOMPARE(traffic.first().at(0).toString(),"RAW");
        QCOMPARE(traffic.last().at(1).toByteArray(),"@half");
        b.stop();
    }
    void journal() {
        QTemporaryDir dir;
        Journal j;
        QVERIFY(dir.isValid());
        const QDateTime time(QDate(2026,12,18),QTime(12,41));
        auto path = dir.filePath("2026-12-18/12/SerialPro-COM201.jsonl");
        for (int i=0;i<2;++i) {
            QVERIFY(j.open(dir.path(),"COM201",time));
            QVERIFY(j.append(time,"RX",QByteArray::fromHex("00ff0a"),"COM201"));
            j.close();
        }
        QFile f(path);
        QVERIFY(f.open(QFile::ReadOnly));
        for (int i=0;i<2;++i) {
            auto entry = QJsonDocument::fromJson(f.readLine());
            QCOMPARE(entry["hex"].toString(),"00ff0a");
            QCOMPARE(entry["endpoint"].toString(),"COM201");
        }
        QVERIFY(f.atEnd());
    }
    void rotateAndExpire() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Journal j;
        const QDateTime first(QDate(2024,2,29),QTime(22,59,59));
        QVERIFY(j.open(dir.path(),"COM9",first));
        QVERIFY(j.append(first,"RX","A","COM9"));
        QVERIFY(j.append(first.addSecs(1),"RX","B","COM9"));
        QVERIFY(j.append(first.addSecs(3601),"RX","C","COM9"));
        j.close();
        QVERIFY(j.error().isEmpty());
        auto a = dir.filePath("2024-02-29/22/SerialPro-COM9.jsonl");
        auto b = dir.filePath("2024-02-29/23/SerialPro-COM9.jsonl");
        auto c = dir.filePath("2024-03-01/00/SerialPro-COM9.jsonl");
        auto payload = [](const QString &path) {
            QFile f(path);
            if (!f.open(QFile::ReadOnly)) return QString();
            return QJsonDocument::fromJson(f.readAll())["hex"].toString();
        };
        QCOMPARE(payload(a),"41");
        QCOMPARE(payload(b),"42");
        QCOMPARE(payload(c),"43");
        QFile other(dir.filePath("2024-02-29/22/notes.jsonl"));
        QVERIFY(other.open(QFile::WriteOnly));
        other.close();
        QFile legacy(dir.filePath("20240101-010203-000-COM9.jsonl"));
        QVERIFY(legacy.open(QFile::WriteOnly));
        QVERIFY(legacy.setFileTime(first.addDays(-10),QFile::FileModificationTime));
        legacy.close();
        QVERIFY(Journal::removeExpired(dir.path(),QDateTime(QDate(2024,3,31),QTime(22,30))).isEmpty());
        QVERIFY(!QFile::exists(a));
        QVERIFY(!legacy.exists());
        QVERIFY(other.exists());
        QVERIFY(QFile::exists(b));
        QVERIFY(QFile::exists(c));
        QVERIFY(Journal::removeExpired(dir.path(),QDateTime(QDate(2024,4,1),QTime(0,0))).isEmpty());
        QVERIFY(!QFile::exists(b));
        QVERIFY(!QDir(dir.filePath("2024-03-01")).exists());
        QVERIFY(other.exists());
    }
    void journalFormats() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Journal j;
        const QDateTime start(QDate(2026,12,18),QTime(23,59,59,978));
        const auto next = start.addMSecs(22);
        const auto raw = QByteArray::fromHex("000a0dff1b");
        const auto text = QString("串口").toUtf8();
        auto read = [](const QString &name) {
            QFile file(name);
            if (!file.open(QFile::ReadOnly)) return QByteArray();
            return file.readAll();
        };
        auto stem = dir.filePath("2026-12-18/23/SerialPro-COM200");
        auto later = dir.filePath("2026-12-19/00/SerialPro-COM200");
        for (auto format : {Journal::Format::Text,Journal::Format::Binary}) {
            QVERIFY(j.open(dir.path(),"COM200",start,format));
            QVERIFY(j.append(start,"TX",text,"COM200"));
            QVERIFY(j.append(start,"IN",raw,"TCP 127.0.0.1:9000"));
            QVERIFY(j.append(start,"TX","!","COM200"));
            QVERIFY(j.append(next,"RX",raw,"COM200"));
            j.close();
            QVERIFY(j.error().isEmpty());
            QVERIFY(j.open(dir.path(),"COM200",next,format));
            QVERIFY(j.append(next,"RX","*","COM200"));
            j.close();
            QVERIFY(j.error().isEmpty());
        }
        QCOMPARE(read(stem+"-TX.bin"),text+"!");
        QCOMPARE(read(stem+"-IN.bin"),raw);
        QCOMPARE(read(later+"-RX.bin"),raw+"*");
        QVERIFY(!QFile::exists(stem+"-RX.bin"));
        auto txt = read(stem+".txt");
        QVERIFY(txt.startsWith("[2026-12-18 23:59:59.978]# TX UTF-8/6 to COM200 >>>\r\n"+text));
        QVERIFY(txt.contains("IN HEX/5 from TCP 127.0.0.1:9000 <<<\r\n00 0A 0D FF 1B"));
        QCOMPARE(read(later+".txt").count("# RX"),2);
        QVERIFY(Journal::removeExpired(dir.path(),start.addMonths(1)).isEmpty());
        QVERIFY(!QDir(dir.filePath("2026-12-18")).exists());
        QCOMPARE(read(later+"-RX.bin"),raw+"*");
        QVERIFY(QFile::exists(later+".txt"));
    }
    void smallRecords() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Journal j;
        const auto now = QDateTime::currentDateTime();
        QVERIFY(j.open(dir.path(),"COM201",now));
        for (int i=0; i<90000; ++i)
            QVERIFY(j.append(now,"RX","x","COM201"));
        QElapsedTimer elapsed;
        elapsed.start();
        j.requestClose();
        qInfo() << "journal stop request (us)" << elapsed.nsecsElapsed()/1000;
        QVERIFY(!j.append(now,"RX","late","COM201"));
        QTRY_VERIFY(j.finished());
        j.close();
        qInfo() << "log drain ms" << elapsed.elapsed();
        QFile f(dir.filePath(now.toString("yyyy-MM-dd/HH") + "/SerialPro-COM201.jsonl"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll().count('\n'),90000);
        QVERIFY(j.error().isEmpty());
    }
    void burstLog() {
        QTemporaryDir dir;
        Journal j;
        QVERIFY(dir.isValid());
        const QDateTime time(QDate(2026,12,18),QTime(12,41));
        auto path = dir.filePath("2026-12-18/12/SerialPro-COM201.jsonl");
        QVERIFY(j.open(dir.path(),"COM201",time));
        QElapsedTimer timer;
        timer.start();
        QByteArray bytes(1024,'x');
        for (int i=0; i<8192; ++i) {
            bytes.replace(0,4,QByteArray::number(i).rightJustified(4,'0'));
            QVERIFY(j.append(time,"RX",bytes,"COM201"));
        }
        j.close();
        qInfo() << "8 MiB log including drain (ms)" << timer.elapsed();
        QVERIFY(j.error().isEmpty());
        QFile file(path);
        QVERIFY(file.open(QFile::ReadOnly));
        for (int i=0; i<8192; ++i) {
            bytes.replace(0,4,QByteArray::number(i).rightJustified(4,'0'));
            QCOMPARE(QJsonDocument::fromJson(file.readLine())["hex"].toString().toLatin1(),bytes.toHex());
        }
        QVERIFY(file.atEnd());
    }
    void throughput() {
        Framer f;
        f.configure(Framer::Length,0,256,{});
        QByteArray chunk(4096,'x');
        int count = 0;
        connect(&f,&Framer::packet,this,[&](QByteArray b){ if (b == QByteArrayView(chunk).first(256)) ++count; });
        QElapsedTimer t;
        t.start();
        for (int i=0;i<32768;++i) f.feed(chunk);
        qInfo() << "128 MiB framing (ms)" << t.elapsed();
        QCOMPARE(count,524288);
    }
};

QTEST_GUILESS_MAIN(Tests)
#include "bridge_tests.moc"
