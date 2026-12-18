#include "framer.h"

Framer::Framer()
{
    timer.setSingleShot(true);
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, &Framer::flush);
}

void Framer::configure(Mode next, int ms, int size, QByteArray sep, QByteArray prefix)
{
    flush();
    mode = next;
    timer.setInterval(ms);
    length = size;
    delimiter = sep;
    header = prefix;
}

void Framer::feed(const QByteArray &bytes)
{
    if (bytes.isEmpty()) return;
    if (mode == Immediate) {
        emit packet(bytes);
        return;
    }
    if (mode == Markers) {
        feedMarkers(bytes);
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

void Framer::feedMarkers(const QByteArray &bytes)
{
    if (header.isEmpty() || delimiter.isEmpty()) {
        emit unframed(bytes);
        return;
    }
    timer.stop();
    const auto previous = pending.size();
    pending += bytes;
    qsizetype start = 0;
    while (start < pending.size()) {
        if (!inFrame) {
            auto pos = pending.indexOf(header, start);
            if (pos < 0) {
                // Keep only a suffix that could become a header on the next read.
                auto keep = qMin(header.size()-1, pending.size()-start);
                while (keep && !QByteArrayView(pending).endsWith(QByteArrayView(header).first(keep)))
                    --keep;
                pos = pending.size() - keep;
                if (pos > start) emit unframed(pending.mid(start,pos-start));
                start = pos;
                break;
            }
            if (pos > start) emit unframed(pending.mid(start,pos-start));
            start = pos;
            inFrame = true;
        }
        const auto scan = qMax(start + header.size(), previous - delimiter.size() + 1);
        auto tail = pending.indexOf(delimiter, scan);
        if (tail < 0) break;
        auto end = tail + delimiter.size();
        emit packet(pending.mid(start,end-start));
        start = end;
        inFrame = false;
    }
    pending.remove(0,start);
    if (pending.size() >= 1024 * 1024) flush();
    else if (!pending.isEmpty() && timer.interval() > 0) timer.start();
}

void Framer::flush()
{
    timer.stop();
    inFrame = false;
    if (!pending.isEmpty()) {
        QByteArray bytes;
        bytes.swap(pending);
        if (mode == Markers) emit unframed(bytes);
        else emit packet(bytes);
    }
}
