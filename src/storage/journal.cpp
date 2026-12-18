#include "journal.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

bool Journal::open(const QString &path)
{
    close();
    std::unique_lock lock(mutex);
    ready = stopping = false;
    failure.clear();
    writer = std::thread(&Journal::run, this, path);
    changed.wait(lock, [this] { return ready; });
    return failure.isEmpty();
}

bool Journal::append(const QDateTime &time, const QString &direction, const QByteArray &bytes, const QString &endpoint)
{
    std::lock_guard lock(mutex);
    if (!failure.isEmpty() || stopping || !ready) return false;
    queued += bytes.size() + 128 + 2 * endpoint.size();
    if (queued > 16 * 1024 * 1024) {
        failure = "日志队列已满，已停止记录";
        stopping = true;
        changed.notify_one();
        return false;
    }
    pending.append({time, direction, bytes, endpoint});
    if (queued >= 65536) changed.notify_one();
    return true;
}

QString Journal::error()
{
    std::lock_guard lock(mutex);
    return failure;
}

void Journal::close()
{
    if (!writer.joinable()) return;
    {
        std::lock_guard lock(mutex);
        stopping = true;
    }
    changed.notify_one();
    writer.join();
    pending.clear();
    queued = 0;
}

void Journal::run(QString path)
{
    QFile file(path);
    std::unique_lock lock(mutex);
    if (!file.open(QIODevice::Append | QIODevice::WriteOnly)) failure = file.errorString();
    ready = true;
    changed.notify_one();
    if (!failure.isEmpty()) return;
    QList<Record> batch;
    QByteArray buffer;
    while (true) {
        changed.wait_for(lock, std::chrono::milliseconds(200),
                         [this] { return stopping || queued >= 65536; });
        if (pending.isEmpty()) {
            if (stopping) break;
            continue;
        }
        batch.swap(pending);
        queued = 0;
        lock.unlock();
        buffer.resize(0);
        bool ok = true;
        for (const auto &r : std::as_const(batch)) {
            QJsonObject entry{{"time", r.time.toString(Qt::ISODateWithMs)},
                              {"direction", r.direction}, {"endpoint", r.endpoint}, {"hex", QString::fromLatin1(r.bytes.toHex())}};
            buffer += QJsonDocument(entry).toJson(QJsonDocument::Compact);
            buffer += '\n';
            if (buffer.size() >= 262144) {
                ok = file.write(buffer) == buffer.size();
                if (!ok) break;
                buffer.resize(0);
            }
        }
        ok = ok && file.write(buffer) == buffer.size() && file.flush();
        batch.clear();
        lock.lock();
        if (!ok) {
            failure = file.errorString();
            break;
        }
    }
}
