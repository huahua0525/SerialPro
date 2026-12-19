#pragma once
#include <QTextCharFormat>
#include <QStringConverter>

class QTextCursor;

class AnsiColor {
public:
    void insert(QTextCursor &cursor, const QByteArray &bytes, bool enabled, const QColor &base, bool underline);
private:
    void apply(const QByteArray &parameters);
    QByteArray pending;
    QStringDecoder decoder{QStringConverter::Utf8};
    QTextCharFormat style;
};
