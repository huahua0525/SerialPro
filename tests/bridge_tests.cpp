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
        auto path = dir.filePath("test.jsonl");
        for (int i=0;i<2;++i) {
            QVERIFY(j.open(path));
            QVERIFY(j.append(QDateTime::currentDateTime(),"RX",QByteArray::fromHex("00ff0a"),"COM201"));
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
    void burstLog() {
        QTemporaryDir dir;
        Journal j;
        auto path = dir.filePath("burst.jsonl");
        QVERIFY(j.open(path));
        QElapsedTimer timer;
        timer.start();
        QByteArray bytes(1024,'x');
        for (int i=0; i<8192; ++i) {
            bytes.replace(0,4,QByteArray::number(i).rightJustified(4,'0'));
            QVERIFY(j.append(QDateTime::currentDateTime(),"RX",bytes,"COM201"));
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
