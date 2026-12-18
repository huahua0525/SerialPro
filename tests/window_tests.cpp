#include "ui/window.h"
#include "ui/monitor.h"
#include <QtTest>
#include <QComboBox>
#include <QPlainTextEdit>


class WindowTests : public QObject {
    Q_OBJECT
private slots:
    void layout() {
        QApplication::setStyle("Fusion");
        Window w;
        w.setAttribute(Qt::WA_DontShowOnScreen);
        w.show();
        QTest::qWait(100);
        auto boxes = w.findChildren<QComboBox *>();
        for (auto box : boxes) {
            if (box->findText("串口 ↔ UDP") >= 0) {
                for (int i=1; i<=4; ++i) {
                    box->setCurrentIndex(i);
                    QCoreApplication::processEvents();
                }
            }
            if (box->findText("固定长度") >= 0) box->setCurrentIndex(3);
        }
        auto monitor = w.findChild<Monitor *>("monitor");
        QVERIFY(monitor);
        auto now = QDateTime::currentDateTime();
        for (auto dir : {"RX","OUT","IN","TX"})
            monitor->add(now,dir,QByteArray::fromHex("AA550100020304FF"));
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
