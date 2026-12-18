#include "ui/window.h"
#include "ui/monitor.h"
#include <QtTest>
#include <QComboBox>
#include <QCheckBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QLineEdit>


class WindowTests : public QObject {
    Q_OBJECT
private slots:
    void ansiColors() {
        Monitor m;
        auto console = m.findChild<QPlainTextEdit *>("console");
        auto boxes = m.findChildren<QCheckBox *>();
        m.findChild<QPushButton *>("textMode")->click();
        auto now = QDateTime::currentDateTime();
        m.add(now,"RX","\x1b[3");
        QTRY_VERIFY(console->toPlainText().contains("RX"));
        m.add(now,"RX","1mred\x1b[38;5;46mgreen");
        m.add(now,"TX","normal");
        m.add(now,"RX","continued\x1b[38;2;10;20;30;104mrgb\x1b[0mreset");
        QTRY_VERIFY(console->toPlainText().contains("reset"));
        auto format = [console](QString word) {
            return console->document()->find(word).charFormat();
        };
        QCOMPARE(format("red").foreground().color(),QColor("#cd0000"));
        QCOMPARE(format("green").foreground().color(),QColor("#00ff00"));
        QCOMPARE(format("continued").foreground().color(),QColor("#00ff00"));
        QCOMPARE(format("normal").foreground().color(),QColor("#e3ebf7"));
        QCOMPARE(format("rgb").foreground().color(),QColor(10,20,30));
        QCOMPARE(format("rgb").background().color(),QColor("#5c5cff"));
        QCOMPARE(format("reset").foreground().color(),QColor("#e3ebf7"));
        QVERIFY(!console->toPlainText().contains('['));
        for (auto box : boxes)
            if (box->text() == "ANSI 彩色") box->setChecked(false);
        m.add(now,"RX","\x1b[91mplain");
        QTRY_VERIFY(console->toPlainText().contains("plain"));
        QCOMPARE(format("plain").foreground().color(),QColor("#e3ebf7"));
        QVERIFY(!console->toPlainText().contains("91m"));
    }
    void layout() {
        QApplication::setStyle("Fusion");
        Window w;
        w.setAttribute(Qt::WA_DontShowOnScreen);
        w.show();
        QTest::qWait(100);
        QVERIFY(w.grab().save("empty.png"));
        auto boxes = w.findChildren<QComboBox *>();
        for (auto box : boxes) {
            if (box->findText("串口 ↔ UDP") >= 0) {
                for (int i=1; i<=4; ++i) {
                    box->setCurrentIndex(i);
                    QCoreApplication::processEvents();
                }
            }
            if (box->findText("串口 ↔ UDP") >= 0) box->setCurrentIndex(0);
            if (box->findText("固定长度") >= 0) {
                box->setCurrentText("包头包尾");
                QCOMPARE(box->currentIndex(),4);
            }
        }
        QVERIFY(w.findChild<QLineEdit *>("prefix")->isVisible());
        QVERIFY(w.findChild<QLineEdit *>("suffix")->isVisible());
        auto monitor = w.findChild<Monitor *>("monitor");
        QVERIFY(monitor);
        auto now = QDateTime::currentDateTime();
        for (auto dir : {"RX","OUT","IN","TX"})
            monitor->add(now,dir,QByteArray::fromHex("AA550100020304FF0D0A"));
        QTest::qWait(150);
        auto console = w.findChild<QPlainTextEdit *>("console");
        QVERIFY(console->toPlainText().contains("AA 55"));
        QVERIFY(w.grab().save("preview.png"));
        for (int i=0;i<10000;++i) monitor->add(now,"RX","byte");
        QTest::qWait(120);
        QVERIFY(console->blockCount() <= 204);
    }
};
QTEST_MAIN(WindowTests)
#include "window_tests.moc"
