#include "ui/window.h"
#include "ui/monitor.h"
#include <QtTest>
#include <QComboBox>
#include <QAbstractItemView>
#include <QPlainTextEdit>
#include <QPaintEvent>
#include <QCheckBox>
#include <QPushButton>
#include <QLineEdit>


class WindowTests : public QObject {
    Q_OBJECT
private slots:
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
        QVERIFY(console->toPlainText().endsWith("[2500 B]"));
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
