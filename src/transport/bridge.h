#pragma once
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QTimer>
#include "framing/framer.h"

struct Port {
    QString name, serial;
    int baud = 115200;
    QSerialPort::DataBits bits = QSerialPort::Data8;
    QSerialPort::Parity parity = QSerialPort::NoParity;
    QSerialPort::StopBits stop = QSerialPort::OneStop;
    QSerialPort::FlowControl flow = QSerialPort::NoFlowControl;
};

struct Route {
    enum Mode { None, Serial, Server, Client, Udp } mode = None;
    Port port;
    QString host;
    quint16 remote = 0, local = 0;
    QHostAddress bind = QHostAddress::LocalHost;
};

class Bridge : public QObject {
    Q_OBJECT
public:
    Bridge();
    void start(const Port &port, const Route &route, bool reconnect);
    void stop();
    void send(const QByteArray &bytes);
    Framer framer;
    bool online() const;
    quint16 localPort() const;
    // A sequential device can replace the primary UART in integration tests.
    explicit Bridge(QIODevice *device);
signals:
    void traffic(QString direction, QByteArray bytes, QString endpoint);
    void status(QString primary, QString route, bool online);
    void problem(QString message);
private:
    void maintain();
    void updateStatus();
    void transmit(QIODevice *output, const QByteArray &bytes, const QString &label, const QString &endpoint);
    void forward(const QByteArray &bytes);
    void incoming(const QByteArray &bytes, const QString &endpoint);
    void openPort(QSerialPort &port, const Port &settings, const QList<QSerialPortInfo> &ports);
    QSerialPort primary, secondary;
    QIODevice *source;
    QTcpServer server;
    QTcpSocket client;
    QList<QTcpSocket *> peers;
    QUdpSocket udp;
    QTimer retry;
    Port config;
    Route route;
    bool running = false, reconnect = false;
};
