#pragma once
#include "ansicolor.h"
#include <map>
#include <QWidget>
#include <QDateTime>

class QPlainTextEdit;
class QCheckBox;
class QPushButton;
class QLabel;

class Monitor : public QWidget {
    Q_OBJECT
public:
    Monitor();
    void add(const QDateTime &time, const QString &direction, const QByteArray &bytes);
    void reset();
private:
    void render();
    struct Row { QDateTime time; QString direction; QByteArray bytes; };
    QList<Row> rows;
    std::map<QString,AnsiColor> streams;
    bool displayGap = false;
    QPlainTextEdit *console;
    QCheckBox *stamp, *color, *follow;
    QPushButton *hex, *pause;
    QLabel *counts;
    qint64 rx = 0, tx = 0, skipped = 0;
    qsizetype queued = 0;
};
