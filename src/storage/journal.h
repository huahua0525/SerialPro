#pragma once
#include <QDateTime>
#include <QList>
#include <condition_variable>
#include <thread>
#include <mutex>

class Journal {
public:
    ~Journal() { close(); }
    bool open(const QString &path);
    bool append(const QDateTime &time, const QString &direction, const QByteArray &bytes, const QString &endpoint);
    QString error();
    void close();
private:
    struct Record { QDateTime time; QString direction; QByteArray bytes; QString endpoint; };
    void run(QString path);
    std::mutex mutex;
    std::condition_variable changed;
    std::thread writer;
    QList<Record> pending;
    qsizetype queued = 0;
    QString failure;
    bool ready = false, stopping = false;
};
