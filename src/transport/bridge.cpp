#include "bridge.h"
#include <QSerialPortInfo>
#include <algorithm>
#include <utility>

namespace {
QString networkEndpoint(const QString &protocol, const QHostAddress &address, quint16 port)
{
    bool v4;
    const auto ip = address.toIPv4Address(&v4);
    const QString host = v4 ? QHostAddress(ip).toString() : "[" + address.toString() + "]";
    return protocol + " " + host + ":" + QString::number(port);
}

QString tcpEndpoint(const QTcpSocket &socket)
{
    return networkEndpoint("TCP",socket.peerAddress(),socket.peerPort());
}
}

Bridge::Bridge() : Bridge(nullptr) {}

Bridge::Bridge(QIODevice *device) : source(device ? device : &primary)
{
    connect(source, &QIODevice::readyRead, this, [this] {
        if (running) framer.feed(source->readAll());
    });
    connect(&framer, &Framer::unframed, this, [this](const QByteArray &bytes) {
        emit traffic("RAW", bytes, config.name);
    });
    connect(&framer, &Framer::packet, this, [this](const QByteArray &bytes) {
        emit traffic("RX", bytes, config.name);
        forward(bytes);
    });
    for (auto port : {&primary, &secondary}) {
        connect(port, &QSerialPort::errorOccurred, this, [this, port](auto error) {
            if (!running || error == QSerialPort::NoError) return;
            emit problem(port->portName() + " · " + port->errorString());
            if (error == QSerialPort::ResourceError || error == QSerialPort::ReadError ||
                error == QSerialPort::WriteError) {
                QTimer::singleShot(0, this, [this, port] {
                    if (!running || !port->isOpen() || port->error() == QSerialPort::NoError) return;
                    if (port == &primary) framer.flush();
                    port->close();
                    updateStatus();
                });
            }
        });
    }
    connect(&secondary, &QIODevice::readyRead, this, [this] { incoming(secondary.readAll(),route.port.name); });
    connect(&server, &QTcpServer::newConnection, this, [this] {
        while (auto peer = server.nextPendingConnection()) {
            peers.append(peer);
            connect(peer, &QTcpSocket::readyRead, this, [this, peer] { incoming(peer->readAll(),tcpEndpoint(*peer)); });
            connect(peer, &QTcpSocket::disconnected, this, [this, peer] {
                peers.removeOne(peer);
                peer->deleteLater();
                updateStatus();
            });
            updateStatus();
        }
    });
    connect(&client, &QTcpSocket::readyRead, this, [this] { incoming(client.readAll(),tcpEndpoint(client)); });
    connect(&client, &QTcpSocket::stateChanged, this, [this] { updateStatus(); });
    connect(&client, &QTcpSocket::errorOccurred, this, [this] {
        if (running) emit problem(client.errorString());
    });
    connect(&udp, &QUdpSocket::readyRead, this, [this] {
        while (udp.hasPendingDatagrams()) {
            QHostAddress addr;
            quint16 port;
            QByteArray bytes(udp.pendingDatagramSize(), Qt::Uninitialized);
            auto n = udp.readDatagram(bytes.data(), bytes.size(), &addr, &port);
            if (n < 0) { emit problem(udp.errorString()); break; }
            if (addr.isEqual(QHostAddress(route.host)) && port == route.remote)
                incoming(bytes.left(n),networkEndpoint("UDP",addr,port));
        }
    });
    connect(&retry, &QTimer::timeout, this, &Bridge::maintain);
}

void Bridge::start(const Port &settings, const Route &target, bool automatic)
{
    stop();
    config = settings;
    route = target;
    reconnect = automatic;
    running = true;
    maintain();
    retry.start(1500);
}

void Bridge::stop()
{
    running = false;
    retry.stop();
    reconnect = false;
    // Release the primary before final packet delivery, and both before network teardown.
    if (primary.isOpen()) primary.close();
    framer.flush();
    if (secondary.isOpen()) secondary.close();
    server.close();
    for (auto peer : std::as_const(peers)) {
        peer->disconnect(this);
        peer->abort();
        peer->deleteLater();
    }
    peers.clear();
    client.abort();
    udp.close();
    updateStatus();
}

bool Bridge::online() const { return running && source->isOpen(); }
quint16 Bridge::localPort() const
{
    return route.mode == Route::Udp ? udp.localPort() : server.serverPort();
}

void Bridge::openPort(QSerialPort &port, const Port &settings, const QList<QSerialPortInfo> &ports)
{
    auto found = std::find_if(ports.begin(), ports.end(), [&](const auto &info) {
        return info.portName() == settings.name &&
               (settings.serial.isEmpty() || info.serialNumber() == settings.serial);
    });
    if (port.isOpen() && found == ports.end()) {
        if (&port == &primary) framer.flush();
        port.close();
    }
    if (port.isOpen() || (retry.isActive() && !reconnect)) return;
    if (found == ports.end()) {
        emit problem(settings.name + " · 设备未就绪");
        return;
    }
    port.setPort(*found);
    if (port.setBaudRate(settings.baud) && port.setDataBits(settings.bits) &&
        port.setParity(settings.parity) && port.setStopBits(settings.stop) &&
        port.setFlowControl(settings.flow))
        port.open(QIODevice::ReadWrite);
}

void Bridge::maintain()
{
    if (!running) return;
    if (source == &primary || route.mode == Route::Serial) {
        const auto ports = QSerialPortInfo::availablePorts();
        if (source == &primary) openPort(primary, config, ports);
        if (route.mode == Route::Serial) openPort(secondary, route.port, ports);
    }
    if (!retry.isActive() || reconnect) {
        if (route.mode == Route::Server && !server.isListening() &&
            !server.listen(route.bind, route.local)) emit problem(server.errorString());
        if (route.mode == Route::Client && client.state() == QAbstractSocket::UnconnectedState)
            client.connectToHost(route.host, route.remote);
        if (route.mode == Route::Udp && udp.state() != QAbstractSocket::BoundState &&
            !udp.bind(route.bind, route.local)) emit problem(udp.errorString());
    }
    updateStatus();
}

void Bridge::updateStatus()
{
    QString state = "未启用";
    const QString down = reconnect ? "等待重连" : "已断开";
    if (running) {
        switch (route.mode) {
        case Route::Serial: state = secondary.isOpen() ? secondary.portName() : down; break;
        case Route::Server: state = server.isListening() ?
            QString("监听 %1 · %2 个连接").arg(localPort()).arg(peers.size()) : down; break;
        case Route::Client: state = client.state() == QAbstractSocket::ConnectedState ? "TCP 已连接" :
            client.state() == QAbstractSocket::UnconnectedState ? down : QString("连接中"); break;
        case Route::Udp: state = udp.state() == QAbstractSocket::BoundState ?
            QString("UDP · %1").arg(localPort()) : down; break;
        default: break;
        }
    }
    emit status(!running ? QString("未连接") : online() ? config.name + " 已连接" : down, state, online());
}

void Bridge::transmit(QIODevice *output, const QByteArray &bytes, const QString &label, const QString &endpoint)
{
    if (!output->isWritable() || output->bytesToWrite() + bytes.size() > 4 * 1024 * 1024) {
        emit problem(label + " · 未连接或发送队列已满，数据已丢弃");
        return;
    }
    auto n = output->write(bytes);
    if (n > 0) emit traffic(label, bytes.left(n), endpoint);
    if (n != bytes.size()) emit problem(label + " · 写入不完整 " + output->errorString());
}

void Bridge::send(const QByteArray &bytes) { transmit(source, bytes, "TX", config.name); }

void Bridge::incoming(const QByteArray &bytes, const QString &endpoint)
{
    if (!running || bytes.isEmpty()) return;
    emit traffic("IN", bytes, endpoint);
    send(bytes);
}

void Bridge::forward(const QByteArray &bytes)
{
    switch (route.mode) {
    case Route::None: break;
    case Route::Serial: transmit(&secondary, bytes, "OUT", route.port.name); break;
    case Route::Client:
        if (client.state() == QAbstractSocket::ConnectedState) transmit(&client, bytes, "OUT", tcpEndpoint(client));
        else emit problem("TCP 未连接，本包未转发");
        break;
    case Route::Server:
        if (peers.isEmpty()) emit problem("暂无客户端，本包未转发");
        for (auto peer : std::as_const(peers)) transmit(peer, bytes, "OUT", tcpEndpoint(*peer));
        break;
    case Route::Udp:
        if (udp.state() == QAbstractSocket::BoundState &&
            udp.writeDatagram(bytes, QHostAddress(route.host), route.remote) == bytes.size())
            emit traffic("OUT", bytes, networkEndpoint("UDP",QHostAddress(route.host),route.remote));
        else emit problem("UDP 发送失败 · " + udp.errorString());
        break;
    }
}
