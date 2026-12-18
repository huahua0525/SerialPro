#pragma once
#include <QDateTime>
#include <QList>
#include <atomic>
#include <condition_variable>
#include <QThreadPool>
#include <mutex>

class Journal {
public:
    enum class Format { JsonLines, Text, Binary };
    Journal();
    ~Journal() { close(); }
    bool open(const QString &directory, const QString &port, const QDateTime &start, Format format = Format::JsonLines);
    static QString removeExpired(const QString &directory, const QDateTime &now);
    bool append(const QDateTime &time, const QString &direction, const QByteArray &bytes, const QString &endpoint);
    QString error();
    void requestClose();
    bool finished() const { return drained.load(); }
    void close();
private:
    struct Record { QDateTime time; QString direction; QByteArray bytes; QString endpoint; };
    void run(QString directory, QString port, QDateTime start, Format format);
    std::mutex mutex;
    std::condition_variable changed;
    QList<Record> pending;
    qsizetype queued = 0;
    QString failure;
    std::atomic_bool drained{true};
    bool ready = false, stopping = false;
    QThreadPool writer;
};
