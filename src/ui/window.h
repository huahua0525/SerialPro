#pragma once
#include "transport/bridge.h"
#include "storage/journal.h"
#include "preferences.h"
#include <QWidget>
#include <atomic>
#include <future>
#include <QThread>

class Monitor;
class QComboBox;
class QLineEdit;
class QLabel;
class QPushButton;
class QSpinBox;
class QCheckBox;
class QFormLayout;

class Window : public QWidget {
public:
    explicit Window(const QString &dataDirectory);
    ~Window() override;
private:
    void closeEvent(QCloseEvent *event) override;
    struct PortFields {
        QComboBox *name, *bits, *parity, *stop, *flow;
        QSpinBox *baud;
        QString preferredName, preferredSerial;
        void setup(QFormLayout *form);
        void bindSettings(Preferences &preferences, const QString &group);
        Port read() const;
    } primary, secondary;
    void updatePorts(const QList<QSerialPortInfo> &available);
    void toggle();
    void stopSession();
    void finishJournal();
    bool applyFrame();
    void showError(const QString &message);
    void checkJournal();
    void maintainLogs();
    Preferences preferences;
    QThread ioThread{this};
    Bridge *bridge = nullptr;
    Journal journal;
    Monitor *monitor;
    QWidget *settings;
    QComboBox *mode, *frame, *logFormat;
    QLineEdit *host, *bind, *delimiter, *prefix, *suffix;
    QSpinBox *remote, *local, *size, *timeout;
    QLabel *state, *target, *notice, *logState;
    QPushButton *connectButton, *sendButton;
    QCheckBox *automatic, *logging;
    QString directory;
    QDateTime lastCleanup;
    std::future<QString> cleanup;
    bool active = false, closing = false, exitRequested = false, scanning = false;
    std::atomic_bool recording{false};
};
