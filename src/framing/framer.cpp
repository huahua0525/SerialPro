#include "framer.h"

Framer::Framer()
{
    timer.setSingleShot(true);
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, &Framer::flush);
}

void Framer::configure(Mode next, int ms, int size, QByteArray sep)
{
    flush();
    mode = next;
    timer.setInterval(ms);
    length = size;
    delimiter = sep;
}

void Framer::feed(const QByteArray &bytes)
{
    if (bytes.isEmpty()) return;
    if (mode == Immediate) {
        emit packet(bytes);
        return;
    }
    const auto overlap = qMax<qsizetype>(0, pending.size() - delimiter.size() + 1);
    pending += bytes;
    qsizetype start = 0;
    while (start < pending.size()) {
        qsizetype end = -1;
        if (mode == Length && length > 0 && pending.size() - start >= length)
            end = start + length;
        if (mode == Delimiter && !delimiter.isEmpty()) {
            auto pos = pending.indexOf(delimiter, qMax(start, overlap));
            if (pos >= 0) end = pos + delimiter.size();
        }
        if (end < 0) break;
        emit packet(pending.mid(start, end - start));
        start = end;
    }
    pending.remove(0, start);
    timer.stop();
    if (pending.size() >= 1024 * 1024) flush();
    else if (!pending.isEmpty() && timer.interval() > 0) timer.start();
}

void Framer::flush()
{
    timer.stop();
    if (!pending.isEmpty()) {
        QByteArray bytes;
        bytes.swap(pending);
        emit packet(bytes);
    }
}
