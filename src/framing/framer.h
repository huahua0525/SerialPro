#pragma once
#include <QTimer>

class Framer : public QObject {
    Q_OBJECT
public:
    enum Mode { Immediate, Idle, Length, Delimiter };
    Framer();
    void configure(Mode mode, int ms, int length, QByteArray delimiter);
    void feed(const QByteArray &bytes);
    void flush();
signals:
    void packet(QByteArray bytes);
private:
    QTimer timer;
    Mode mode = Immediate;
    int length = 1;
    QByteArray pending, delimiter;
};
