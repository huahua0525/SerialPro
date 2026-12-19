#include "ansicolor.h"
#include <QTextCursor>

namespace {
QColor indexed(int index)
{
    static constexpr QRgb palette[] = {
        0x000000, 0xcd0000, 0x00cd00, 0xcdcd00, 0x0000ee, 0xcd00cd, 0x00cdcd, 0xe5e5e5,
        0x7f7f7f, 0xff0000, 0x00ff00, 0xffff00, 0x5c5cff, 0xff00ff, 0x00ffff, 0xffffff
    };
    if (index < 16) return QColor::fromRgb(palette[index]);
    if (index < 232) {
        static constexpr int levels[] = {0,95,135,175,215,255};
        int n = index - 16;
        return QColor(levels[n/36],levels[n/6%6],levels[n%6]);
    }
    int gray = 8 + 10 * (index - 232);
    return QColor(gray,gray,gray);
}
}

void AnsiColor::apply(const QByteArray &parameters)
{
    auto args = parameters.split(';');
    auto value = [&args](int i) {
        bool ok;
        int n = args[i].toInt(&ok);
        return ok && n <= 255 ? n : -1;
    };
    for (int i=0; i<args.size(); ++i) {
        int code = args[i].isEmpty() ? 0 : value(i);
        if (code == 0) style = QTextCharFormat();
        else if (code == 39) style.clearForeground();
        else if (code == 49) style.clearBackground();
        else if (code >= 30 && code <= 37) style.setForeground(indexed(code-30));
        else if (code >= 40 && code <= 47) style.setBackground(indexed(code-40));
        else if (code >= 90 && code <= 97) style.setForeground(indexed(code-90+8));
        else if (code >= 100 && code <= 107) style.setBackground(indexed(code-100+8));
        else if (code == 38 || code == 48) {
            if (++i >= args.size()) return;
            int mode = value(i);
            QColor color;
            if (mode == 5 && i+1 < args.size()) {
                int n = value(++i);
                if (n < 0) continue;
                color = indexed(n);
            } else if (mode == 2 && i+3 < args.size()) {
                int r = value(i+1), g = value(i+2), b = value(i+3);
                i += 3;
                if (r < 0 || g < 0 || b < 0) continue;
                color = QColor(r,g,b);
            } else return;
            if (code == 38) style.setForeground(color);
            else style.setBackground(color);
        }
    }
}

void AnsiColor::insert(QTextCursor &cursor, const QByteArray &bytes, bool enabled, const QColor &base, bool underline)
{
    const QByteArray data = pending.isEmpty() ? bytes : pending + bytes;
    pending.clear();
    auto write = [&](qsizetype start, qsizetype length) {
        if (!length) return;
        auto format = enabled ? style : QTextCharFormat();
        if (!format.hasProperty(QTextFormat::ForegroundBrush))
            format.setForeground(base);
        if (underline) format.setFontUnderline(true);
        QString text = decoder(QByteArrayView(data).sliced(start,length));
        if (!text.isEmpty()) cursor.insertText(text,format);
    };

    qsizetype start = 0;
    for (auto esc = data.indexOf('\x1b'); esc >= 0; esc = data.indexOf('\x1b',start)) {
        write(start,esc-start);
        auto end = esc+1;
        if (end < data.size() && data[end] != '[') {
            start = end;
            continue;
        }
        if (end < data.size()) ++end;
        // Bound incomplete controls even on arbitrary binary input.
        while (end < data.size() && end-esc < 128 &&
               ((data[end] >= '0' && data[end] <= '9') || data[end] == ';')) ++end;
        if (end == data.size() && end-esc < 128) {
            pending = data.mid(esc);
            return;
        }
        if (end < data.size() && data[end] == 'm') {
            apply(data.mid(esc+2,end-esc-2));
            start = end+1;
        } else {
            start = esc+1;
        }
    }
    write(start,data.size()-start);
}
