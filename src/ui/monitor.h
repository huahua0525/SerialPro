#pragma once
#include "ansicolor.h"
#include "parsing/decoder.h"
#include <QCache>
#include <mutex>
#include <QWidget>
#include <QDateTime>

class Preferences;
class QPlainTextEdit;
class QPushButton;
class QLabel;

class Monitor : public QWidget {
    Q_OBJECT
public:
    Monitor();
    void bindSettings(Preferences &preferences);
    void add(const QDateTime &time, const QString &direction, const QByteArray &bytes, const QString &endpoint);
    void reset();
private:
    void render();
    void applyDecoder();
    DecodeSettings decoding;
    std::shared_ptr<Decoder> decoder;
    Preferences *preferences = nullptr;
    QPushButton *decodeButton;
    QObject *decodeJob = nullptr;
    qsizetype decodedOffset = 0;
    void clearDisplay();
    void trimHistory();
    void insertHeader(QTextCursor &cursor, const QColor &accent);
    struct Row { QDateTime time; QString direction; QByteArray bytes; QString endpoint; QString decoded; };
    std::mutex queueMutex;
    bool paused = false, firstRow = true;
    QList<Row> rows, batch;
    qsizetype offset = 0;
    bool packetHex = false, packetColor = false, gapAfterBatch = false, resetStreams = false;
    QList<qint64> packetStarts;
    qint64 removedBlocks = 0;
    QTimer *continuation;
    QCache<QString,AnsiColor> streams{256};
    bool displayGap = false;
    QPlainTextEdit *console;
    QPushButton *stamp, *color, *follow;
    QPushButton *text, *hex, *wrap, *pause;
    QLabel *counts, *routeCounts;
    qint64 rx = 0, tx = 0, incoming = 0, outgoing = 0, skipped = 0;
    qsizetype queued = 0;
};
