#include "monitor.h"
#include <QPlainTextEdit>
#include <QCheckBox>
#include <QBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollBar>
#include <QTimer>
#include <QFontDatabase>

Monitor::Monitor()
{
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    auto tools = new QHBoxLayout;
    layout->addLayout(tools);
    auto option = [tools](QString label, bool on = true) {
        auto box = new QCheckBox(label);
        box->setChecked(on);
        tools->addWidget(box);
        return box;
    };
    hex = option("HEX");
    stamp = option("时间戳");
    color = option("ANSI 彩色");
    color->setToolTip("取消 HEX 后按报文中的 ANSI 颜色控制码显示文字");
    color->setEnabled(!hex->isChecked());
    connect(hex,&QCheckBox::toggled,color,&QCheckBox::setDisabled);
    connect(hex,&QCheckBox::toggled,this,[this] { streams.clear(); });
    auto wrap = option("自动换行");
    follow = option("跟随");
    pause = option("暂停显示", false);
    tools->addStretch();
    auto clear = new QPushButton("清屏");
    tools->addWidget(clear);
    console = new QPlainTextEdit;
    console->setObjectName("console");
    console->setReadOnly(true);
    console->setMaximumBlockCount(2000);
    auto font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
#ifdef Q_OS_WIN
    font.setFamily("Consolas");
#endif
    font.setPointSize(11);
    console->setFont(font);
    console->setPlaceholderText("等待通信数据…\n\nRX   串口接收        TX   串口发送\nIN   转发端接收      OUT  转发端发送");
    layout->addWidget(console,1);
    counts = new QLabel;
    counts->setObjectName("stats");
    layout->addWidget(counts);
    connect(clear,&QPushButton::clicked,this,[this] {
        streams.clear();
        console->clear();
        rows.clear();
        queued = 0;
    });
    connect(wrap,&QCheckBox::toggled,this,[this](bool on) {
        console->setLineWrapMode(on ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    });
    auto refresh = new QTimer(this);
    connect(refresh,&QTimer::timeout,this,&Monitor::render);
    refresh->start(50);
    render();
}

void Monitor::reset()
{
    streams.clear();
    rx = tx = skipped = 0;
    rows.clear();
    queued = 0;
    console->clear();
}

void Monitor::add(const QDateTime &time, const QString &direction, const QByteArray &bytes)
{
    if (direction == "RX") rx += bytes.size();
    if (direction == "TX") tx += bytes.size();
    if (pause->isChecked() || rows.size() >= 200 || queued >= 32768) {
        displayGap = true;
        ++skipped;
        return;
    }
    queued += bytes.size();
    rows.append({time,direction,bytes});
}

void Monitor::render()
{
    counts->setText(QString("RX   %1 B        TX   %2 B        省略显示   %3 条").arg(rx).arg(tx).arg(skipped));
    if (rows.isEmpty()) {
        if (displayGap) {
            streams.clear();
            displayGap = false;
        }
        return;
    }
    QTextCursor cursor(console->document());
    cursor.movePosition(QTextCursor::End);
    auto scroll = console->verticalScrollBar();
    int before = scroll->value();
    cursor.beginEditBlock();
    for (const Row &r : std::as_const(rows)) {
        if (cursor.position()) cursor.insertBlock();
        QTextCharFormat format;
        format.setForeground(QColor("#91a5bf"));
        if (stamp->isChecked()) cursor.insertText(r.time.toString("HH:mm:ss.zzz  "),format);
        QString ink = r.direction == "RX" ? "#56e1c3" : r.direction == "TX" ? "#ffca78" :
                      r.direction == "IN" ? "#c6acff" : "#81beff";
        format.setForeground(QColor(ink));
        cursor.insertText(r.direction.leftJustified(5),format);
        auto preview = r.bytes.left(2048);
        if (hex->isChecked())
            cursor.insertText(QString::fromLatin1(preview.toHex(' ').toUpper()),format);
        else
            streams[r.direction].insert(cursor,preview,color->isChecked());
        if (r.bytes.size() > preview.size()) {
            streams.erase(r.direction);
            cursor.insertText(QString(" … [%1 B]").arg(r.bytes.size()),format);
        }
    }
    cursor.endEditBlock();
    if (displayGap) {
        streams.clear();
        displayGap = false;
    }
    scroll->setValue(follow->isChecked() ? scroll->maximum() : before);
    rows.clear();
    queued = 0;
}
