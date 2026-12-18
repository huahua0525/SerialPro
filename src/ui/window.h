#pragma once
#include "transport/bridge.h"
#include "storage/journal.h"
#include <QWidget>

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
    Window();
    ~Window() override;
private:
    struct PortFields {
        QComboBox *name, *bits, *parity, *stop, *flow;
        QSpinBox *baud;
        void setup(QFormLayout *form);
        Port read() const;
    } primary, secondary;
    void scan();
    void toggle();
    bool applyFrame();
    void showError(const QString &message);
    void checkJournal();
    Bridge bridge;
    Journal journal;
    Monitor *monitor;
    QWidget *settings;
    QComboBox *mode, *frame;
    QLineEdit *host, *bind, *delimiter, *prefix, *suffix;
    QSpinBox *remote, *local, *size, *timeout;
    QLabel *state, *target, *notice, *logState;
    QPushButton *connectButton, *sendButton;
    QCheckBox *automatic, *logging;
    QString directory;
    bool active = false, recording = false;
};
