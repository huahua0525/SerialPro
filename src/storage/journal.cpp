#include "journal.h"
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QUrl>
#include <QJsonDocument>
#include <QJsonObject>

namespace {
bool linked(const QFileInfo &entry)
{
    return entry.isSymLink() || entry.isJunction();
}

QString openHour(QFile &file, const QString &root, const QString &name, const QDateTime &time)
{
    QDir day(QDir(root).filePath(time.date().toString(Qt::ISODate)));
    QDir hour(day.filePath(time.time().toString("HH")));
    const auto path = hour.filePath(name);
    if (linked(QFileInfo(root)) || linked(QFileInfo(day.path())) || linked(QFileInfo(hour.path())) || linked(QFileInfo(path)))
        return "日志路径包含链接 " + path;
    if (!hour.mkpath(".")) return "无法创建日志目录 " + hour.path();
    file.setFileName(path);
    if (!file.open(QIODevice::Append | QIODevice::WriteOnly)) return file.errorString();
    return {};
}
}

QString Journal::removeExpired(const QString &directory, const QDateTime &now)
{
    if (directory.isEmpty() || !now.isValid()) return "日志清理参数无效";
    QDir root(directory);
    if (!root.exists() || linked(QFileInfo(directory))) return {};
    const auto cutoff = now.addMonths(-1);
    const auto folders = QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks;
    const auto files = QDir::Files | QDir::NoSymLinks;
    const QRegularExpression logName(R"(^SerialPro-[A-Za-z0-9._~%-]+\.jsonl$)");
    const QRegularExpression legacy(R"(^\d{8}-\d{6}-\d{3}-.+\.jsonl$)");
    QString error;
    auto removeLog = [&error](const QFileInfo &info) {
        QFile file(info.absoluteFilePath());
        if (!linked(info) && !file.remove() && file.exists())
            error = "无法清理过期日志 " + file.fileName() + " · " + file.errorString();
    };
    for (const auto &entry : root.entryInfoList({"*.jsonl"},files)) {
        if (legacy.match(entry.fileName()).hasMatch() &&
            QDateTime::fromString(entry.fileName().left(19),"yyyyMMdd-HHmmss-zzz").isValid() &&
            entry.lastModified() <= cutoff)
            removeLog(entry);
    }
    for (const auto &day : root.entryInfoList(folders)) {
        const auto date = QDate::fromString(day.fileName(),"yyyy-MM-dd");
        if (!date.isValid() || date > cutoff.date() || linked(day)) continue;
        QDir dates(day.absoluteFilePath());
        for (const auto &hour : dates.entryInfoList({"??"},folders)) {
            const auto time = QTime::fromString(hour.fileName(),"HH");
            if (!time.isValid() || linked(hour)) continue;
            if (date == cutoff.date() && time.hour() > cutoff.time().hour()) continue;
            QDir logs(hour.absoluteFilePath());
            for (const auto &entry : logs.entryInfoList({"SerialPro-*.jsonl"},files))
                if (logName.match(entry.fileName()).hasMatch()) removeLog(entry);
            dates.rmdir(hour.fileName()); // Only succeeds for an empty directory.
        }
        root.rmdir(day.fileName());
    }
    return error;
}

bool Journal::open(const QString &directory, const QString &port, const QDateTime &start)
{
    close();
    std::unique_lock lock(mutex);
    ready = stopping = false;
    failure.clear();
    writer = std::thread(&Journal::run, this, directory, port, start);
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

void Journal::run(QString directory, QString port, QDateTime start)
{
    const auto name = "SerialPro-" + QString::fromLatin1(QUrl::toPercentEncoding(port)) + ".jsonl";
    auto current = start;
    QFile file;
    std::unique_lock lock(mutex);
    failure = openHour(file,directory,name,current);
    ready = true;
    changed.notify_one();
    if (!failure.isEmpty()) return;
    QList<Record> batch;
    QByteArray buffer;
    auto writeBuffer = [&] {
        if (!buffer.isEmpty() && file.write(buffer) != buffer.size()) return false;
        buffer.resize(0);
        return true;
    };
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
        QString error;
        for (const auto &r : std::as_const(batch)) {
            if (r.time.date() != current.date() || r.time.time().hour() != current.time().hour()) {
                if (!writeBuffer() || !file.flush()) {
                    error = file.errorString();
                    break;
                }
                file.close();
                current = r.time;
                error = openHour(file,directory,name,current);
                if (!error.isEmpty()) break;
            }
            QJsonObject entry{{"time", r.time.toString(Qt::ISODateWithMs)},
                              {"direction", r.direction}, {"endpoint", r.endpoint}, {"hex", QString::fromLatin1(r.bytes.toHex())}};
            buffer += QJsonDocument(entry).toJson(QJsonDocument::Compact);
            buffer += '\n';
            if (buffer.size() >= 262144 && !writeBuffer()) {
                error = file.errorString();
                break;
            }
        }
        if (error.isEmpty() && (!writeBuffer() || !file.flush())) error = file.errorString();
        batch.clear();
        lock.lock();
        if (!error.isEmpty()) {
            failure = error;
            break;
        }
    }
}
