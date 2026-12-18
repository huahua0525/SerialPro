#include "journal.h"
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QUrl>
#include <QJsonDocument>
#include <QJsonObject>
#include <map>
#include <algorithm>

namespace {
bool linked(const QFileInfo &entry)
{
    return entry.isSymLink() || entry.isJunction();
}

QString prepareHour(const QString &root, const QDateTime &time, QDir &hour)
{
    QDir day(QDir(root).filePath(time.date().toString(Qt::ISODate)));
    hour = QDir(day.filePath(time.time().toString("HH")));
    if (linked(QFileInfo(root)) || linked(QFileInfo(day.path())) || linked(QFileInfo(hour.path())))
        return "日志路径包含链接 " + hour.path();
    if (!hour.mkpath(".")) return "无法创建日志目录 " + hour.path();
    return {};
}

QString openFile(QFile &file, const QDir &hour, const QString &name)
{
    const auto path = hour.filePath(name);
    if (linked(QFileInfo(path))) return "日志路径包含链接 " + path;
    file.setFileName(path);
    if (!file.open(QIODevice::Append | QIODevice::WriteOnly)) return file.errorString();
    return {};
}

struct Output {
    QFile file;
    QByteArray buffer;

    bool writeBuffer()
    {
        if (!buffer.isEmpty() && file.write(buffer) != buffer.size()) return false;
        buffer.resize(0);
        return true;
    }
};

void appendText(QByteArray &buffer, const QDateTime &time, const QString &direction,
                const QString &endpoint, const QByteArray &bytes)
{
    const bool readable = bytes.isValidUtf8() && std::none_of(bytes.cbegin(),bytes.cend(),[](unsigned char c) {
        return c == 127 || (c < 32 && c != '\r' && c != '\n' && c != '\t');
    });
    const bool sent = direction == "TX" || direction == "OUT";
    buffer += time.toString("[yyyy-MM-dd HH:mm:ss.zzz]# ").toUtf8();
    buffer += direction.toUtf8();
    buffer += readable ? " UTF-8/" : " HEX/";
    buffer += QByteArray::number(bytes.size());
    buffer += sent ? " to " : " from ";
    buffer += endpoint.toUtf8();
    buffer += sent ? " >>>\r\n" : " <<<\r\n";
    buffer += readable ? bytes : bytes.toHex(' ').toUpper();
    if (!buffer.endsWith('\n')) buffer += "\r\n";
    buffer += "\r\n";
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
    const QRegularExpression logName(R"(^SerialPro-[A-Za-z0-9._~%-]+(?:\.(?:jsonl|txt)|-(?:RX|TX|IN|OUT|RAW)\.bin)$)");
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
            for (const auto &entry : logs.entryInfoList({"SerialPro-*"},files))
                if (logName.match(entry.fileName()).hasMatch()) removeLog(entry);
            dates.rmdir(hour.fileName()); // Only succeeds for an empty directory.
        }
        root.rmdir(day.fileName());
    }
    return error;
}

Journal::Journal()
{
    writer.setMaxThreadCount(1);
    writer.setExpiryTimeout(-1);
}

bool Journal::open(const QString &directory, const QString &port, const QDateTime &start, Format format)
{
    close();
    std::unique_lock lock(mutex);
    ready = stopping = false;
    failure.clear();
    drained = false;
    writer.start([this,directory,port,start,format] {
        run(directory,port,start,format);
        std::lock_guard guard(mutex);
        drained = true;
        changed.notify_all();
    });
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

void Journal::requestClose()
{
    if (finished()) return;
    {
        std::lock_guard lock(mutex);
        stopping = true;
    }
    changed.notify_one();
}

void Journal::close()
{
    requestClose();
    std::unique_lock lock(mutex);
    changed.wait(lock,[this] { return finished(); });
    ready = false;
    pending.clear();
    queued = 0;
}

void Journal::run(QString directory, QString port, QDateTime start, Format format)
{
    const auto stem = "SerialPro-" + QString::fromLatin1(QUrl::toPercentEncoding(port));
    const auto name = format == Format::Text ? stem + ".txt" : stem + ".jsonl";
    auto current = start;
    std::map<QString,Output> outputs;
    std::unique_lock lock(mutex);
    QDir hour;
    failure = prepareHour(directory,start,hour);
    if (failure.isEmpty() && format != Format::Binary)
        failure = openFile(outputs[name].file,hour,name);
    ready = true;
    changed.notify_one();
    if (!failure.isEmpty()) return;
    QList<Record> batch;
    auto flush = [&]() -> QString {
        for (auto &pair : outputs) {
            auto &output = pair.second;
            if (!output.writeBuffer() || !output.file.flush()) return output.file.errorString();
        }
        return {};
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
                error = flush();
                if (!error.isEmpty()) break;
                outputs.clear();
                current = r.time;
                error = prepareHour(directory,current,hour);
                if (!error.isEmpty()) break;
            }
            auto &output = outputs[format == Format::Binary ? r.direction : name];
            if (!output.file.isOpen()) {
                auto path = name;
                if (format == Format::Binary)
                    path = stem + "-" + QString::fromLatin1(QUrl::toPercentEncoding(r.direction)) + ".bin";
                error = openFile(output.file,hour,path);
                if (!error.isEmpty()) break;
            }
            auto &buffer = output.buffer;
            if (format == Format::Binary) {
                buffer += r.bytes;
            } else if (format == Format::Text) {
                appendText(buffer,r.time,r.direction,r.endpoint,r.bytes);
            } else {
                QJsonObject entry{{"time", r.time.toString(Qt::ISODateWithMs)},
                                  {"direction", r.direction}, {"endpoint", r.endpoint},
                                  {"hex", QString::fromLatin1(r.bytes.toHex())}};
                buffer += QJsonDocument(entry).toJson(QJsonDocument::Compact);
                buffer += '\n';
            }
            if (buffer.size() >= 262144 && !output.writeBuffer()) {
                error = output.file.errorString();
                break;
            }
        }
        if (error.isEmpty()) error = flush();
        batch.clear();
        lock.lock();
        if (!error.isEmpty()) {
            failure = error;
            break;
        }
    }
}
