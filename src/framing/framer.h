#pragma once
#include <QTimer>

class Framer : public QObject {
    Q_OBJECT
public:
    enum Mode { Immediate, Idle, Length, Delimiter, Markers };
    Framer();
    void configure(Mode mode, int ms, int length, QByteArray delimiter, QByteArray header = {});
    void feed(const QByteArray &bytes);
    void flush();
signals:
    void unframed(QByteArray bytes);
    void packet(QByteArray bytes);
private:
    QTimer timer;
    Mode mode = Immediate;
    int length = 1;
    void feedMarkers(const QByteArray &bytes);
    bool inFrame = false;
    QByteArray pending, delimiter, header;
};
