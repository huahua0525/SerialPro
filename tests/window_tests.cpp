#include "ui/window.h"
#include "ui/decodedialog.h"
#include "ui/theme.h"
#include "ui/monitor.h"
#include <QtTest>
#include <QComboBox>
#include <QClipboard>
#include <QTextBlock>
#include <QAbstractItemView>
#include <QPlainTextEdit>
#include <QPaintEvent>
#include <QCheckBox>
#include <QPushButton>
#include <QLineEdit>
#include <QLabel>
#include <QSpinBox>
#include <QSettings>
#include <QAbstractEventDispatcher>
#include <QSemaphore>
#include <QScrollBar>


class WindowTests : public QObject {
    Q_OBJECT
private slots:
    void customFields() {
        DecodeSettings s;
        s.mode = DecodeSettings::Fields;
        s.prefix = s.suffix = 1;
        s.rules = "温度 0 i16le\n编号 2 u16be\n电压 4 f32le\n名称 8 utf8 3\n原文 11 hex 2";
        Decoder d(s);
        QVERIFY2(d.error().isEmpty(),qPrintable(d.error()));
        QVERIFY(d.accepts("RX"));
        QVERIFY(!d.accepts("TX"));
        QVERIFY(!d.accepts("RAW"));
        QCOMPARE(d.decode(QByteArray::fromHex("AA FEFF 1234 0000C03F E6B58B 00FF 55")),
                 "{\n  \"温度\": -2,\n  \"编号\": 4660,\n  \"电压\": 1.5,\n  \"名称\": \"测\",\n  \"原文\": \"00 FF\"\n}");
        QVERIFY(d.decode("aa").contains("超出"));
        QVERIFY(d.decode("a").contains("包头"));
        s.rules = "id 0 u64be";
        QVERIFY(Decoder(s).decode(QByteArray(10,char(255))).contains("18446744073709551615"));
        for (auto rule : {"x 1 u32","x -1 i8","x 0 hex 0","x 0 u8\nx 1 u8","x 0 utf8"}) {
            s.rules = rule;
            QVERIFY(!Decoder(s).error().isEmpty());
        }
    }
    void protobufPackets() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QFile::exists(":/protobuf/LICENSE"));
        QFile child(dir.filePath("child.proto"));
        QVERIFY(child.open(QIODevice::WriteOnly));
        child.write(R"(syntax="proto3"; message Child { string name = 1; })");
        child.close();
        QFile proto(dir.filePath("设备.proto"));
        QVERIFY(proto.open(QIODevice::WriteOnly));
        proto.write(R"(syntax="proto3"; package demo;
            import "child.proto";
            import "google/protobuf/timestamp.proto";
            message Device {
              uint32 id = 1;
              Child child = 2;
              repeated sint32 values = 3;
              google.protobuf.Timestamp time = 4;
              message Inner { string text = 1; }
            }
            message Other { bool valid = 1; })");
        proto.close();
        DecodeSettings s;
        s.mode = DecodeSettings::Protobuf;
        s.path = proto.fileName();
        s.message = "demo.Device";
        Decoder d(s);
        QVERIFY2(d.error().isEmpty(),qPrintable(d.error()));
        QCOMPARE(d.messages(),QStringList({"demo.Device","demo.Device.Inner","demo.Other"}));
        auto bytes = QByteArray::fromHex("089601 12050A03E6B58B 1A020102 22020801");
        auto output = d.decode(bytes);
        const auto object = QJsonDocument::fromJson(output.toUtf8()).object().value("demo.Device").toObject();
        QCOMPARE(object.value("id").toInt(),150);
        QCOMPARE(object.value("child").toObject().value("name").toString(),"测");
        QCOMPARE(object.value("values").toArray(),QJsonArray({-1,1}));
        QCOMPARE(object.value("time").toObject().value("seconds").toInt(),1);
        QVERIFY(d.decode(bytes.chopped(1)).contains("解析失败"));
        Monitor parent;
        parent.setStyleSheet(Theme::stylesheet());
        DecodeDialog dialog(&parent,s);
        dialog.setAttribute(Qt::WA_DontShowOnScreen);
        dialog.show();
        QCOMPARE(dialog.findChild<QComboBox *>("rootMessage")->currentText(),s.message);
        dialog.findChild<QLineEdit *>("sampleHex")->setText(bytes.toHex(' '));
        dialog.findChild<QPushButton *>("apply")->click();
        QCOMPARE(dialog.findChild<QPlainTextEdit *>("preview")->toPlainText(),output);
        QVERIFY(dialog.grab().save("protobuf.png"));
        auto tree = dialog.findChild<QPlainTextEdit *>("preview");
        auto values = tree->document()->find("\"values\"");
        values.setPosition(values.selectionStart());
        QTest::mouseClick(tree->viewport(),Qt::LeftButton,Qt::NoModifier,tree->cursorRect(values).center()-QPoint(9,0));
        QVERIFY(tree->toPlainText().contains("[ … ]"));
        QVERIFY(!tree->toPlainText().contains("-1,"));
        Preferences prefs(dir.filePath("settings.ini"));
        DecodeDialog::save(prefs,s);
        prefs.flush();
        Preferences restored(dir.filePath("settings.ini"));
        Monitor m;
        m.bindSettings(restored);
        auto console = m.findChild<QPlainTextEdit *>("console");
        for (auto direction : {"RX","TX","RX"})
            m.add(QDateTime::currentDateTime(),direction,bytes,"COM1");
        QTRY_COMPARE(console->toPlainText().count("08 96 01"),3);
        QVERIFY(!console->toPlainText().contains("\"id\": 150"));
        QTextCursor hit(console->document());
        for (bool parsed : {true,false,true}) {
            hit = console->document()->find("08 96 01",hit);
            QVERIFY(!hit.isNull());
            QCOMPARE(hit.charFormat().fontUnderline(),parsed);
        }
        m.add(QDateTime::currentDateTime(),"RX",bytes,"COM1");
        m.reset();
        QTest::qWait(100);
        QVERIFY(console->toPlainText().isEmpty());
        s.message = "missing";
        QVERIFY(!Decoder(s).error().isEmpty());
        QVERIFY(proto.open(QIODevice::WriteOnly));
        proto.write("syntax = broken;");
        proto.close();
        QVERIFY(Decoder(s).error().contains("设备.proto"));
    }
    void nanopbPackets() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile proto(dir.filePath("sample.proto"));
        QVERIFY(proto.open(QIODevice::WriteOnly));
        proto.write(R"(syntax="proto3";
            import "nanopb.proto";
            message Reading {
                uint32 id = 1;
                sint32 value = 2;
                uint32 time = 3;
                string name = 4 [(nanopb).max_size = 20];
                repeated uint32 data = 5 [(nanopb).max_count = 6];
            }
            message Packet { oneof payload { bytes raw = 1; Reading reading = 2; } })");
        proto.close();
        DecodeSettings s;
        s.mode = DecodeSettings::Protobuf;
        s.path = proto.fileName();
        s.message = "Packet";
        Decoder plain(s);
        QVERIFY2(plain.error().isEmpty(),qPrintable(plain.error()));
        QCOMPARE(plain.messages(),QStringList({"Reading","Packet"}));
        // Wire fixtures from nanopb 0.4.9.3, with and without PB_ENCODE_DELIMITED.
        const auto bytes = QByteArray::fromHex("120808D209103118AE2C");
        auto output = plain.decode(bytes);
        QVERIFY(output.contains("\"reading\": {"));
        QVERIFY(output.contains("\"id\": 1234"));
        QVERIFY(output.contains("\"value\": -25"));
        QVERIFY(output.contains("\"time\": 5678"));

        s.delimited = true;
        s.prefix = s.suffix = 1;
        Decoder framed(s);
        QCOMPARE(framed.decode(QByteArray::fromHex("AA0A120808D209103118AE2C55")),output);
        for (auto malformed : {"AA55","AA8055","AA020855","AA000055"})
            QVERIFY(framed.decode(QByteArray::fromHex(malformed)).startsWith("解析失败"));
        const auto longPacket = QByteArray::fromHex("0A8001")+QByteArray(128,'a');
        QCOMPARE(framed.decode(QByteArray::fromHex("AA8301")+longPacket+"!"),plain.decode(longPacket));
        Preferences prefs(dir.filePath("test.ini"));
        DecodeDialog::save(prefs,s);
        DecodeDialog dialog(nullptr,DecodeDialog::restore(prefs));
        QVERIFY(dialog.settings().delimited);
        QCOMPARE(dialog.settings().message,s.message);
        QFile local(dir.filePath("nanopb.proto"));
        QVERIFY(local.open(QIODevice::WriteOnly));
        local.write("syntax = broken;");
        local.close();
        QVERIFY(Decoder(s).error().contains("nanopb.proto"));
    }
    void hoverPacket() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile proto(dir.filePath("token.proto"));
        QVERIFY(proto.open(QIODevice::WriteOnly));
        proto.write(R"(syntax="proto3";
            message TokenData { uint32 a = 1; uint32 b = 2; uint32 c = 3; uint32 token = 4; }
            message TypePacket { oneof payload { TokenData acquire = 12; } })");
        proto.close();
        Preferences prefs(dir.filePath("test.ini"));
        DecodeSettings s;
        s.mode = DecodeSettings::Protobuf;
        s.path = proto.fileName();
        s.message = "TypePacket";
        s.direction = "*";
        s.prefix = 14;
        s.suffix = 3;
        DecodeDialog::save(prefs,s);
        Monitor m;
        m.bindSettings(prefs);
        m.setStyleSheet(Theme::stylesheet());
        m.setAttribute(Qt::WA_DontShowOnScreen);
        m.resize(900,420);
        m.show();
        auto console = m.findChild<QPlainTextEdit *>("console");
        const auto bytes = QByteArray::fromHex("6500230012345678000000000101"
                                              "621408F8ACD1910110F8ACD1910118F8ACD1910120018194AA");
        QCOMPARE(bytes.size(),39);
        m.add(QDateTime::currentDateTime(),"TX",bytes,"COM201");
        QTRY_VERIFY(console->toPlainText().endsWith("81 94 AA"));
        auto block = console->document()->lastBlock();
        QCOMPARE(block.text(),QString::fromLatin1(bytes.toHex(' ').toUpper()));
        QTextCursor cursor(block);
        for (int i=0; i<block.text().size(); ++i) {
            cursor.setPosition(block.position()+i+1);
            QCOMPARE(cursor.charFormat().fontUnderline(),i >= 42 && i < 107);
        }
        auto move = [&](int index) {
            cursor.setPosition(block.position()+index);
            QPoint point = console->cursorRect(cursor).center()+QPoint(2,0);
            QMouseEvent event(QEvent::MouseMove,point,console->viewport()->mapToGlobal(point),
                              Qt::NoButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(console->viewport(),&event);
        };
        move(42);
        QTest::qWait(100);
        QVERIFY(!console->findChild<QPlainTextEdit *>("decodeBubble"));
        QTRY_VERIFY_WITH_TIMEOUT(console->findChild<QPlainTextEdit *>("decodeBubble"),1200);
        auto bubble = console->findChild<QPlainTextEdit *>("decodeBubble");
        QVERIFY(bubble->isVisible());
        QCOMPARE(bubble->toPlainText(),Decoder(s).decode(bytes));
        QCOMPARE(bubble->toPlainText(),QString("{\n  \"TypePacket\": {\n    \"acquire\": {\n"
                 "      \"a\": 305419896,\n      \"b\": 305419896,\n      \"c\": 305419896,\n"
                 "      \"token\": 1\n    }\n  }\n}"));
        QVERIFY(!bubble->window()->testAttribute(Qt::WA_TransparentForMouseEvents));
        move(106);
        QVERIFY(bubble->isVisible());
        move(107);
        QTest::qWait(70);
        QVERIFY(bubble->isVisible());
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(console->viewport(),&leave);
        QEnterEvent enter(QPointF(4,4),QPointF(4,4),QPointF(4,4));
        QApplication::sendEvent(bubble->window(),&enter);
        QTest::qWait(420);
        QVERIFY(bubble->isVisible());
        auto toggle = [bubble](const QString &key) {
            auto field = bubble->document()->find(key);
            field.setPosition(field.selectionStart());
            auto pos = bubble->cursorRect(field).center() - QPoint(9,0);
            QTest::mouseClick(bubble->viewport(),Qt::LeftButton,Qt::NoModifier,pos);
        };
        toggle("\"acquire\"");
        QVERIFY(!bubble->toPlainText().contains("token"));
        toggle("\"TypePacket\"");
        QVERIFY(!bubble->toPlainText().contains("acquire"));
        toggle("\"TypePacket\"");
        QVERIFY(bubble->toPlainText().contains("acquire"));
        QVERIFY(!bubble->toPlainText().contains("token"));
        toggle("\"acquire\"");
        QCOMPARE(bubble->toPlainText(),Decoder(s).decode(bytes));
        auto selection = bubble->document()->find("\"token\": 1");
        bubble->setTextCursor(selection);
        m.add(QDateTime::currentDateTime(),"TX",bytes,"COM201");
        QTRY_COMPARE(console->toPlainText().count("SEND"),2);
        QVERIFY(bubble->isVisible());
        QCOMPARE(bubble->textCursor().selectedText(),"\"token\": 1");
        if (QGuiApplication::platformName() == "offscreen") {
            QTest::keyClick(bubble,Qt::Key_C,Qt::ControlModifier);
            QCOMPARE(QGuiApplication::clipboard()->text(),"\"token\": 1");
            toggle("\"acquire\"");
            bubble->window()->findChild<QPushButton *>("copyResult")->click();
            QCOMPARE(QGuiApplication::clipboard()->text(),Decoder(s).decode(bytes));
        }
        QApplication::sendEvent(bubble->window(),&leave);
        QTRY_VERIFY(!bubble->isVisible());
        move(50);
        move(41);
        QTest::qWait(500);
        QVERIFY(!bubble->isVisible());
        move(103);
        QTRY_VERIFY(bubble->isVisible());
        m.reset();
        QVERIFY(!bubble->isVisible());
        m.add(QDateTime::currentDateTime(),"TX",bytes.chopped(1),"COM201");
        QTRY_VERIFY(console->toPlainText().contains("解析失败"));
        QVERIFY(!console->document()->find("62 14").charFormat().fontUnderline());
    }
    void scrollResult() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Preferences prefs(dir.filePath("test.ini"));
        DecodeSettings s;
        s.mode = DecodeSettings::Fields;
        s.rules = "body 0 utf8 8192";
        DecodeDialog::save(prefs,s);
        Monitor m;
        m.bindSettings(prefs);
        m.setAttribute(Qt::WA_DontShowOnScreen);
        m.resize(900,420);
        m.show();
        auto console = m.findChild<QPlainTextEdit *>("console");
        m.add(QDateTime::currentDateTime(),"RX",QByteArray(8192,'a'),"COM1");
        QTRY_VERIFY(console->document()->blockCount() == 3);
        auto cursor = QTextCursor(console->document()->lastBlock());
        console->setTextCursor(cursor);
        console->ensureCursorVisible();
        auto point = console->cursorRect(cursor).center()+QPoint(3,0);
        auto global = console->viewport()->mapToGlobal(point);
        QMouseEvent mouse(QEvent::MouseMove,point,global,Qt::NoButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(console->viewport(),&mouse);
        QTRY_VERIFY_WITH_TIMEOUT(console->findChild<QPlainTextEdit *>("decodeBubble"),1200);
        auto bubble = console->findChild<QPlainTextEdit *>("decodeBubble");
        QVERIFY(bubble->isVisible());
        auto before = console->verticalScrollBar()->value();
        QWheelEvent wheel(point,global,{},QPoint(0,-120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(console->viewport(),&wheel);
        QVERIFY(bubble->verticalScrollBar()->value() > 0);
        QCOMPARE(console->verticalScrollBar()->value(),before);
        if (QGuiApplication::platformName() == "offscreen") {
            bubble->selectAll();
            bubble->copy();
            QCOMPARE(QGuiApplication::clipboard()->text(),Decoder(s).decode(QByteArray(8192,'a')));
        }
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(console->viewport(),&leave);
        QTRY_VERIFY(!bubble->isVisible());
    }
    void customHover() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Preferences prefs(dir.filePath("test.ini"));
        DecodeSettings s;
        s.mode = DecodeSettings::Fields;
        s.rules = "last 12 u8\nfirst 5 utf8 3";
        DecodeDialog::save(prefs,s);
        Monitor m;
        m.bindSettings(prefs);
        auto console = m.findChild<QPlainTextEdit *>("console");
        m.findChild<QPushButton *>("textMode")->click();
        m.add(QDateTime::currentDateTime(),"RX",QByteArray("\x1b[31m")+QString("测").toUtf8()+"skipZ","COM201");
        QTRY_VERIFY(console->toPlainText().endsWith("测skipZ"));
        for (auto word : {"测","skip","Z"}) {
            auto hit = console->document()->find(word);
            QCOMPARE(hit.charFormat().foreground().color(),QColor("#cd0000"));
            QCOMPARE(hit.charFormat().fontUnderline(),QString(word) != "skip");
        }
    }
    void largeDecodedPacket() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Preferences prefs(dir.filePath("settings.ini"));
        DecodeSettings s;
        s.mode = DecodeSettings::Fields;
        s.rules = "data 0 utf8 1048576";
        DecodeDialog::save(prefs,s);
        Monitor m;
        m.bindSettings(prefs);
        auto console = m.findChild<QPlainTextEdit *>("console");
        m.findChild<QPushButton *>("textMode")->click();
        const auto bytes = QByteArray("abcdefgh").repeated(131072);
        const auto now = QDateTime::currentDateTime();
        m.add(now,"RX",bytes,"COM1");
        m.add(now,"TX","done","COM1");
        QTRY_COMPARE_WITH_TIMEOUT(console->document()->lastBlock().text(),QString("done"),10000);
        auto shown = console->toPlainText().remove('\n');
        QCOMPARE(shown.count("RECV"),1);
        QVERIFY(!shown.contains("字段"));
        QVERIFY(shown.contains(QString::fromLatin1(bytes)));
        QVERIFY(console->document()->find("abcdefgh").charFormat().fontUnderline());
        m.reset();
        m.add(now,"RX",bytes,"COM1");
        QCoreApplication::processEvents();
        m.reset();
        m.add(now,"TX","fresh","COM1");
        QTRY_VERIFY(console->toPlainText().endsWith("fresh"));
        QTest::qWait(100);
        QVERIFY(!console->toPlainText().contains("RECV"));
    }
    void decodeDialog() {
        Monitor m;
        m.setStyleSheet(Theme::stylesheet());
        DecodeSettings s;
        s.mode = DecodeSettings::Fields;
        s.rules = "编号 0 u8\n温度 1 i16le";
        DecodeDialog dialog(&m,s);
        dialog.setAttribute(Qt::WA_DontShowOnScreen);
        dialog.show();
        dialog.findChild<QLineEdit *>("sampleHex")->setText("03 FE FF");
        dialog.findChild<QPushButton *>("apply")->click();
        QCOMPARE(dialog.findChild<QPlainTextEdit *>("preview")->toPlainText(),"{\n  \"编号\": 3,\n  \"温度\": -2\n}");
        QVERIFY(dialog.grab().save("decoder.png"));
    }
    void tcpPeerLabels() {
        QTemporaryDir data;
        QVERIFY(data.isValid());
        for (int saved : {2,3}) {
            QSettings prefs(data.filePath("settings.ini"),QSettings::IniFormat);
            prefs.setValue("route/mode",saved);
            prefs.sync();
            Window window(data.path());
            window.setAttribute(Qt::WA_DontShowOnScreen);
            window.show();
            QComboBox *mode = nullptr;
            for (auto box : window.findChildren<QComboBox *>())
                if (box->findText("串口 ↔ UDP") >= 0) mode = box;
            QVERIFY(mode);
            QCOMPARE(mode->currentText(),saved == 2 ? QString("串口 ↔ TCP 客户端") : QString("串口 ↔ TCP 服务端"));
            for (auto role : {Route::Client,Route::Server}) {
                mode->setCurrentText(role == Route::Client ? "串口 ↔ TCP 服务端" : "串口 ↔ TCP 客户端");
                QCOMPARE(mode->currentIndex(),int(role));
                QStringList visible;
                for (auto label : window.findChildren<QLabel *>())
                    if (label->isVisible()) visible << label->text();
                QCOMPARE(visible.contains("绑定 IP"),role == Route::Server);
                QCOMPARE(visible.contains("本地端口"),role == Route::Server);
                QCOMPARE(visible.contains("目标地址"),role == Route::Client);
                QCOMPARE(visible.contains("目标端口"),role == Route::Client);
            }
        }
    }
    void serialRelease() {
        const auto pair = qEnvironmentVariable("SERIALPRO_TEST_PAIR").split(',');
        if (pair.size() != 2) QSKIP("Set SERIALPRO_TEST_PAIR to two dedicated virtual ports");
        QTemporaryDir data;
        QVERIFY(data.isValid());
        QSerialPort a(pair.at(0)), b(pair.at(1));
        for (auto port : {&a,&b}) QVERIFY2(port->open(QIODevice::ReadWrite),qPrintable(port->errorString()));
        a.close();
        b.close();
        {
            QSettings seed(data.filePath("settings.ini"),QSettings::IniFormat);
            seed.setValue("primary/name",pair.at(0));
            seed.setValue("secondary/name",pair.at(1));
            seed.setValue("route/mode",int(Route::Serial));
        }
        Window window(data.path());
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.show();
        QPushButton *toggle = nullptr;
        for (auto button : window.findChildren<QPushButton *>())
            if (button->text() == "打开串口") toggle = button;
        QVERIFY(toggle);
        QCheckBox *logging = nullptr;
        QPushButton *sendButton = nullptr;
        for (auto check : window.findChildren<QCheckBox *>())
            if (check->text() == "保存记录") logging = check;
        for (auto button : window.findChildren<QPushButton *>())
            if (button->text() == "发送") sendButton = button;
        QVERIFY(logging && sendButton);
        const int cycles = 12;
        for (int i=0; i<cycles; ++i) {
            logging->setChecked(i%2 == 0);
            toggle->click();
            QCOMPARE(toggle->text(),"关闭会话");
            QTRY_VERIFY(sendButton->isEnabled());
            for (auto port : {&a,&b}) QVERIFY(!port->open(QIODevice::ReadWrite));
            QTest::qWait(70);
            QElapsedTimer elapsed;
            elapsed.start();
            if (i == cycles-1) window.close();
            else toggle->click();
            const auto click = elapsed.nsecsElapsed()/1000;
            QCoreApplication::processEvents();
            const auto events = elapsed.nsecsElapsed()/1000;
            while ((i == cycles-1 ? window.isVisible() : !toggle->isEnabled()) && elapsed.elapsed() < 5000)
                QTest::qWait(1);
            QVERIFY(i == cycles-1 ? !window.isVisible() : toggle->isEnabled());
            qInfo() << "logging" << logging->isChecked() << "click us" << click
                    << "events us" << events << "completed ms" << elapsed.elapsed();
            for (auto port : {&a,&b}) {
                QVERIFY2(port->open(QIODevice::ReadWrite),qPrintable(port->errorString()));
                port->close();
            }
            if (i != cycles-1) QTRY_VERIFY(toggle->isEnabled());
        }
        QTest::qWait(1800);
        for (auto port : {&a,&b}) QVERIFY2(port->open(QIODevice::ReadWrite),qPrintable(port->errorString()));
    }
    void delayedDriverClose() {
        const auto pair = qEnvironmentVariable("SERIALPRO_TEST_PAIR").split(',');
        if (pair.size() != 2) QSKIP("Requires a dedicated virtual null-modem pair");
        QTemporaryDir data;
        QVERIFY(data.isValid());
        QSerialPort peer(pair.at(1));
        QVERIFY(peer.open(QIODevice::ReadWrite));
        {
            QSettings seed(data.filePath("settings.ini"),QSettings::IniFormat);
            seed.setValue("primary/name",pair.at(0));
            seed.setValue("logging/format",int(Journal::Format::Binary));
        }
        Window window(data.path());
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.show();
        QPushButton *toggle = nullptr, *send = nullptr;
        for (auto button : window.findChildren<QPushButton *>()) {
            if (button->text() == "打开串口") toggle = button;
            if (button->text() == "发送") send = button;
        }
        QVERIFY(toggle && send);
        toggle->click();
        QTRY_VERIFY(send->isEnabled());
        auto console = window.findChild<QPlainTextEdit *>("console");
        const QByteArray bytes = QByteArray::fromHex("aabb0011ff");
        QCOMPARE(peer.write(bytes),bytes.size());
        QTRY_VERIFY(console->toPlainText().contains("AA BB 00 11 FF"));

        // Simulate a driver stall on the actual I/O event loop, without blocking the GUI.
        auto thread = window.findChild<QThread *>("serialIo");
        QVERIFY(thread && thread->eventDispatcher());
        QSemaphore entered;
        QMetaObject::invokeMethod(thread->eventDispatcher(),[&entered] {
            entered.release();
            QThread::msleep(400);
        },Qt::QueuedConnection);
        QVERIFY(entered.tryAcquire(1,2000));
        QElapsedTimer timer;
        timer.start();
        toggle->click();
        QCOMPARE(toggle->text(),"正在关闭…");
        QVERIFY(!toggle->isEnabled());
        QVERIFY(!send->isEnabled());
        bool responsive = false;
        QTimer::singleShot(10,&window,[&responsive] { responsive = true; });
        QTest::qWait(90);
        QVERIFY(responsive);
        QVERIFY(timer.elapsed() < 350);
        QVERIFY(!toggle->isEnabled());
        QTRY_VERIFY(toggle->isEnabled());
        QCOMPARE(toggle->text(),"打开串口");
        QSerialPort probe(pair.at(0));
        QVERIFY(probe.open(QIODevice::ReadWrite));
        QDirIterator files(data.path(),{"*-RX.bin"},QDir::Files,QDirIterator::Subdirectories);
        QVERIFY(files.hasNext());
        QFile log(files.next());
        QVERIFY(log.open(QIODevice::ReadOnly));
        QCOMPARE(log.readAll(),bytes);
    }
    void closeWithPendingWrite() {
        const auto pair = qEnvironmentVariable("SERIALPRO_TEST_PAIR").split(',');
        if (pair.size() != 2) QSKIP("Requires a dedicated virtual null-modem pair");
        QSerialPort peer(pair.at(1));
        QVERIFY2(peer.open(QIODevice::ReadWrite),qPrintable(peer.errorString()));
        Bridge bridge;
        Port port;
        port.name = pair.at(0);
        bridge.start(port,{},true);
        QVERIFY(bridge.online());
        bridge.send(QByteArray(256*1024,'x'));
        QElapsedTimer elapsed;
        elapsed.start();
        bridge.stop();
        qInfo() << "pending write close ms" << elapsed.elapsed();
        QVERIFY(!bridge.online());
        QSerialPort probe(pair.at(0));
        QVERIFY2(probe.open(QIODevice::ReadWrite),qPrintable(probe.errorString()));
        probe.close();
        QTest::qWait(1800);
        QVERIFY(!bridge.online());
        QVERIFY2(probe.open(QIODevice::ReadWrite),qPrintable(probe.errorString()));
    }
    void waitingOverlay() {
        struct PaintTracker : QObject {
            bool center = false;
            bool eventFilter(QObject *object, QEvent *event) override {
                if (event->type() == QEvent::Paint &&
                    static_cast<QPaintEvent *>(event)->region().contains(static_cast<QWidget *>(object)->rect().center()))
                    center = true;
                return false;
            }
        } tracker;
        Monitor monitor;
        monitor.setAttribute(Qt::WA_DontShowOnScreen);
        monitor.resize(900,550);
        monitor.show();
        auto console = monitor.findChild<QPlainTextEdit *>("console");
        console->viewport()->installEventFilter(&tracker);
        QTRY_VERIFY(tracker.center);
        for (int i=0;i<2;++i) {
            tracker.center = false;
            monitor.add(QDateTime::currentDateTime(),"TX","1","COM200");
            QTRY_VERIFY(console->toPlainText().contains("SEND HEX/1 to COM200 >>>"));
            QTRY_VERIFY(tracker.center);
            tracker.center = false;
            monitor.reset();
            QTRY_VERIFY(tracker.center);
        }
    }
    void ansiColors() {
        Monitor m;
        auto console = m.findChild<QPlainTextEdit *>("console");
        auto boxes = m.findChildren<QPushButton *>();
        m.findChild<QPushButton *>("textMode")->click();
        auto now = QDateTime::currentDateTime();
        m.add(now,"RX","\x1b[3","COM201");
        QTRY_VERIFY(console->toPlainText().contains("RECV"));
        m.add(now,"RX","1mred\x1b[38;5;46mgreen","COM201");
        m.add(now,"TX","normal","COM201");
        m.add(now,"RX","continued\x1b[38;2;10;20;30;104mrgb\x1b[0mreset","COM201");
        QTRY_VERIFY(console->toPlainText().contains("reset"));
        auto format = [console](QString word) {
            return console->document()->find(word).charFormat();
        };
        QCOMPARE(format("red").foreground().color(),QColor("#cd0000"));
        QCOMPARE(format("green").foreground().color(),QColor("#00ff00"));
        QCOMPARE(format("continued").foreground().color(),QColor("#00ff00"));
        QCOMPARE(format("normal").foreground().color(),QColor("#91bbff"));
        QCOMPARE(format("rgb").foreground().color(),QColor(10,20,30));
        QCOMPARE(format("rgb").background().color(),QColor("#5c5cff"));
        QCOMPARE(format("reset").foreground().color(),QColor("#74dfbd"));
        QVERIFY(!console->toPlainText().contains("\x1b["));
        for (auto box : boxes)
            if (box->text() == "ANSI 彩色") box->setChecked(false);
        m.add(now,"RX","\x1b[91mplain","COM201");
        QTRY_VERIFY(console->toPlainText().contains("plain"));
        QCOMPARE(format("plain").foreground().color(),QColor("#74dfbd"));
        QVERIFY(!console->toPlainText().contains("91m"));
    }
    void sourceHeaders() {
        Monitor m;
        auto console = m.findChild<QPlainTextEdit *>("console");
        m.findChild<QPushButton *>("textMode")->click();
        auto t = QDateTime::fromString("2026-12-18T23:21:05.148",Qt::ISODateWithMs);
        m.add(t,"TX","Welcome to SCOMM","COM201");
        m.add(t,"IN","\x1b[31mfirst","TCP 192.0.2.10:3012");
        m.add(t,"IN","second","TCP 192.0.2.10:3013");
        QTRY_VERIFY(console->toPlainText().contains("second"));
        QVERIFY(console->toPlainText().startsWith("[2026-12-18 23:21:05.148]# SEND ASCII/16 to COM201 >>>\nWelcome to SCOMM\n\n"));
        QVERIFY(console->toPlainText().contains("RECV ASCII/10 from TCP 192.0.2.10:3012 <<<\nfirst"));
        QCOMPARE(console->document()->find("second").charFormat().foreground().color(),QColor("#c6acff"));
        for (auto button : m.findChildren<QPushButton *>())
            if (button->text() == "时间戳") button->click();
        m.add(t,"RX",QString("测试").toUtf8(),"COM201");
        QTRY_VERIFY(console->toPlainText().endsWith("\n\n# RECV UTF-8/6 from COM201 <<<\n测试"));
        m.add(t,"OUT",QByteArray(2500,'a'),"UDP [2001:db8::1]:65535");
        QTRY_VERIFY(console->toPlainText().contains("SEND ASCII/2500 to UDP [2001:db8::1]:65535 >>>"));
        QVERIFY(console->toPlainText().endsWith(QString(2500,'a')));
    }
    void fullPackets() {
        Monitor m;
        m.setAttribute(Qt::WA_DontShowOnScreen);
        m.resize(960,540);
        m.show();
        auto console = m.findChild<QPlainTextEdit *>("console");
        const auto now = QDateTime::currentDateTime();
        m.findChild<QPushButton *>("textMode")->click();
        const auto sample = QByteArray(3461,'2') + "tail";
        m.add(now,"OUT",sample,"TCP 127.0.0.1:5581");
        QTRY_VERIFY(console->toPlainText().endsWith("SEND ASCII/3465 to TCP 127.0.0.1:5581 >>>\n"+sample));
        QByteArray bytes(1024*1024,Qt::Uninitialized);
        for (int i=0; i<bytes.size(); ++i) bytes[i] = char(i);
        for (bool hex : {false,true}) {
            m.reset();
            if (hex) m.findChild<QPushButton *>("hexMode")->click();
            const auto payload = hex ? bytes : QByteArray("0123456789ABCDEF").repeated(65536);
            const auto expected = QString::fromLatin1(hex ? payload.toHex(' ').toUpper() : payload);
            QElapsedTimer elapsed;
            elapsed.start();
            int ticks = 0;
            QTimer heartbeat;
            connect(&heartbeat,&QTimer::timeout,&m,[&] { ++ticks; });
            heartbeat.start(5);
            m.add(now,"RX",payload,"COM201");
            m.add(now,"TX","OK","COM201");
            QTRY_VERIFY_WITH_TIMEOUT(console->document()->lastBlock().text() == (hex ? "4F 4B" : "OK"),10000);
            heartbeat.stop();
            qInfo() << (hex ? "HEX" : "ASCII") << "1 MiB ms" << elapsed.elapsed() << "heartbeat" << ticks;
            QVERIFY(ticks > 0);
            const auto shown = console->toPlainText().section('\n',1).section("\n\n",0,0);
            QCOMPARE(QString(shown).remove('\n'),expected);
            if (QGuiApplication::platformName() == "offscreen") {
                console->selectAll();
                console->copy();
                QCOMPARE(QGuiApplication::clipboard()->text().section('\n',1,1),expected);
            }
        }
    }
    void packetBoundaries() {
        Monitor m;
        auto console = m.findChild<QPlainTextEdit *>("console");
        m.findChild<QPushButton *>("textMode")->click();
        auto now = QDateTime::currentDateTime();
        m.add(now,"RX","old","COM201");
        auto data = QByteArray(8191,'a') + "测" + QByteArray(8188,'b') + "\x1b[31mred";
        data += QByteArray("\nline").repeated(2500) + "\nend";
        m.add(now,"RX",data,"COM201");
        QTRY_VERIFY(console->document()->lastBlock().text() == "end");
        const auto shown = console->toPlainText();
        QVERIFY(!shown.contains("old"));
        QVERIFY(shown.contains("RECV UTF-8/"));
        QCOMPARE(shown.count("\nline"),2500);
        QCOMPARE(shown.section('\n',1).section("\nline",0,0).remove('\n'),
                 QString(8191,'a')+"测"+QString(8188,'b')+"red");
        QCOMPARE(console->document()->find("red").charFormat().foreground().color(),QColor("#cd0000"));
    }
    void restorePreferences() {
        QTemporaryDir data;
        QVERIFY(data.isValid());
        const auto path = data.filePath("settings.ini");
        {
            QSettings seed(path,QSettings::IniFormat);
            seed.setValue("primary/name","COM_missing");
            seed.setValue("primary/serial","saved-device");
            seed.setValue("secondary/name","COM_other");
            seed.setValue("route/host","192.0.2.32");
            seed.setValue("route/remote",4592);
            seed.setValue("serial/reconnect",false);
            seed.setValue("framing/timeout",0);
        }
        {
            Window first(data.path());
            first.setAttribute(Qt::WA_DontShowOnScreen);
            first.resize(1070,680);
            first.show();
            auto port = first.findChild<QComboBox *>("primaryDevice");
            QCOMPARE(port->currentIndex(),-1);
            QVERIFY(port->placeholderText().contains("COM_missing"));
            first.findChild<QSpinBox *>("primaryBaud")->setValue(230400);
            first.findChild<QSpinBox *>("secondaryBaud")->setValue(57600);
            first.findChild<QComboBox *>("logFormat")->setCurrentText("BIN");
            for (auto box : first.findChildren<QComboBox *>()) {
                if (box->findText("串口 ↔ UDP") >= 0) box->setCurrentText("串口 ↔ UDP");
                if (box->findText("包头包尾") >= 0) box->setCurrentText("包头包尾");
            }
            first.findChild<QLineEdit *>("prefix")->setText("FE 01");
            first.findChild<QPushButton *>("textMode")->click();
            for (auto button : first.findChildren<QPushButton *>())
                if (button->text() == "自动换行" || button->text() == "时间戳") button->click();
            for (auto check : first.findChildren<QCheckBox *>())
                if (check->text() == "HEX 发送" || check->text() == "保存记录") check->click();
            for (auto editor : first.findChildren<QPlainTextEdit *>())
                if (!editor->isReadOnly()) editor->setPlainText("not-for-storage");
            QTRY_COMPARE(QSettings(path,QSettings::IniFormat).value("primary/baud").toInt(),230400);
            QTest::qWait(1300);
            QCOMPARE(port->currentIndex(),-1);
            first.findChild<QLineEdit *>("suffix")->setText("EE 02");
            first.close();
        }
        QFile persisted(path);
        QVERIFY(persisted.open(QFile::ReadOnly));
        QVERIFY(!persisted.readAll().contains("not-for-storage"));
        persisted.close();
        {
            Window second(data.path());
            second.setAttribute(Qt::WA_DontShowOnScreen);
            second.show();
            QCOMPARE(second.QWidget::size(),QSize(1070,680));
            QCOMPARE(second.findChild<QComboBox *>("primaryDevice")->currentIndex(),-1);
            QCOMPARE(second.findChild<QSpinBox *>("primaryBaud")->value(),230400);
            QCOMPARE(second.findChild<QSpinBox *>("secondaryBaud")->value(),57600);
            auto format = second.findChild<QComboBox *>("logFormat");
            QCOMPARE(format->currentText(),"BIN");
            QVERIFY(!format->isEnabled());
            QCOMPARE(second.findChild<QLineEdit *>("prefix")->text(),"FE 01");
            QCOMPARE(second.findChild<QLineEdit *>("suffix")->text(),"EE 02");
            QVERIFY(second.findChild<QLineEdit *>("suffix")->isVisible());
            QVERIFY(second.findChild<QPushButton *>("textMode")->isChecked());
            QVERIFY(!second.findChild<QPushButton *>("hexMode")->isChecked());
            QCOMPARE(second.findChild<QPlainTextEdit *>("console")->lineWrapMode(),QPlainTextEdit::NoWrap);
            bool host = false, remote = false, timeout = false;
            for (auto edit : second.findChildren<QLineEdit *>())
                if (edit->text() == "192.0.2.32" && edit->isVisible()) host = true;
            for (auto spin : second.findChildren<QSpinBox *>()) {
                if (spin->value() == 4592 && spin->isVisible()) remote = true;
                if (spin->value() == 0 && spin->isVisible()) timeout = true;
            }
            QVERIFY(host && remote && timeout);
            for (auto check : second.findChildren<QCheckBox *>()) {
                if (check->text() == "HEX 发送") QVERIFY(check->isChecked());
                if (check->text() == "自动重连") QVERIFY(!check->isChecked());
            }
            for (auto button : second.findChildren<QPushButton *>())
                if (button->text() == "时间戳") QVERIFY(!button->isChecked());
            auto device = second.findChild<QComboBox *>("primaryDevice");
            QVERIFY(device->isEnabled());
            device->addItem("COM_test","new-device");
            device->setCurrentIndex(device->count()-1);
            second.close();
        }
        QSettings saved(path,QSettings::IniFormat);
        QCOMPARE(saved.value("primary/name").toString(),"COM_test");
        QCOMPARE(saved.value("primary/serial").toString(),"new-device");
        QCOMPARE(saved.value("secondary/name").toString(),"COM_other");
    }
    void layout() {
        QApplication::setStyle("Fusion");
        QTemporaryDir logs;
        QVERIFY(logs.isValid());
        Window w(logs.path());
        w.setAttribute(Qt::WA_DontShowOnScreen);
        w.show();
        QTest::qWait(100);
        QVERIFY(w.grab().save("empty.png"));
        auto boxes = w.findChildren<QComboBox *>();
        auto format = w.findChild<QComboBox *>("logFormat");
        QVERIFY(format);
        QCOMPARE(format->currentText(),"JSONL");
        QCOMPARE(format->itemText(1),"TXT");
        QCOMPARE(format->itemText(2),"BIN");
        for (auto check : w.findChildren<QCheckBox *>()) {
            if (check->text() != "保存记录") continue;
            check->setChecked(false);
            QVERIFY(!format->isEnabled());
            check->setChecked(true);
            QVERIFY(format->isEnabled());
        }
        for (auto box : boxes) {
            if (box->findText("串口 ↔ UDP") >= 0) {
                for (int i=1; i<=4; ++i) {
                    box->setCurrentIndex(i);
                    QCoreApplication::processEvents();
                }
            }
            if (box->findText("串口 ↔ UDP") >= 0) box->setCurrentIndex(2);
            if (box->findText("固定长度") >= 0) {
                auto popup = box->view()->window();
                QVERIFY(popup != &w);
                popup->setAttribute(Qt::WA_DontShowOnScreen);
                box->showPopup();
                QTest::qWait(80);
                auto snapshot = popup->grab().toImage();
                QVERIFY(snapshot.save("dropdown.png"));
                for (int y=0; y<snapshot.height(); ++y)
                    QVERIFY(snapshot.pixelColor(4,y).lightness() < 140);
                box->hidePopup();
                box->setCurrentText("包头包尾");
                QCOMPARE(box->currentIndex(),4);
            }
        }
        QVERIFY(w.findChild<QLineEdit *>("prefix")->isVisible());
        QVERIFY(w.findChild<QLineEdit *>("suffix")->isVisible());
        auto monitor = w.findChild<Monitor *>("monitor");
        QVERIFY(monitor);
        auto now = QDateTime::currentDateTime();
        format->setCurrentText("TXT");
        monitor->add(now,"TX","1","COM200");
        QTest::qWait(80);
        QVERIFY(w.grab().save("first-packet.png"));
        monitor->reset();
        format->setCurrentText("JSONL");
        for (auto dir : {"RX","OUT","IN","TX"})
            monitor->add(now,dir,QByteArray::fromHex("AA550100020304FF0D0A"),
                         QString(dir) == "RX" || QString(dir) == "TX" ? "COM9" : "TCP 192.168.1.28:52106");
        QTest::qWait(150);
        auto console = w.findChild<QPlainTextEdit *>("console");
        QVERIFY(console->toPlainText().contains("AA 55"));
        QVERIFY(console->toPlainText().contains("SEND HEX/10 to TCP 192.168.1.28:52106 >>>"));
        QVERIFY(w.grab().save("hex.png"));
        monitor->reset();
        monitor->findChild<QPushButton *>("textMode")->click();
        for (auto box : boxes)
            if (box->findText("固定长度") >= 0) box->setCurrentIndex(0);
        monitor->add(now,"IN","AT+STATUS?","TCP 192.168.1.28:52106");
        monitor->add(now,"TX","AT+STATUS?","COM9");
        monitor->add(now.addMSecs(12),"RX","STATUS: OK, TEMP: 24.6 C","COM9");
        monitor->add(now.addMSecs(12),"OUT","STATUS: OK, TEMP: 24.6 C","TCP 192.168.1.28:52106");
        monitor->add(now.addMSecs(147),"IN","AT+VERSION?","TCP 192.168.1.52:48120");
        monitor->add(now.addMSecs(147),"TX","AT+VERSION?","COM9");
        QTRY_VERIFY(console->toPlainText().contains("AT+VERSION"));
        QCoreApplication::processEvents();
        QVERIFY(w.grab().save("preview.png"));
        for (int i=0;i<10000;++i) monitor->add(now,"RX","byte","COM9");
        QTest::qWait(120);
        QVERIFY(console->blockCount() <= 618);
    }
};
QTEST_MAIN(WindowTests)
#include "window_tests.moc"
