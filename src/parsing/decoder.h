#pragma once
#include <QStringList>
#include <memory>

struct DecodeSettings {
    enum Mode { Off, Fields, Protobuf } mode = Off;
    QString direction = "RX";
    int prefix = 0, suffix = 0;
    QString rules, path, message;
    bool delimited = false;
};

struct ByteRange {
    qsizetype begin, end; // Half-open offsets in the original packet.
};

class Decoder {
public:
    explicit Decoder(const DecodeSettings &settings);
    ~Decoder();
    QString error() const;
    QStringList messages() const;
    QString decode(const QByteArray &packet, QList<ByteRange> *ranges = nullptr) const;
    bool accepts(const QString &direction) const;
private:
    struct Data;
    std::unique_ptr<Data> data;
};
