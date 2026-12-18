#include "monitor.h"
#include "theme.h"
#include <QPainter>
#include <QPlainTextEdit>
#include <QCheckBox>
#include <QBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollBar>
#include <QTimer>
#include <QFontDatabase>

namespace {
class Console : public QPlainTextEdit {
protected:
    void paintEvent(QPaintEvent *event) override
    {
        QPlainTextEdit::paintEvent(event);
        if (!document()->isEmpty()) return;
        QPainter painter(viewport());
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(viewport()->rect().center());
        auto gradient = QLinearGradient(-180,0,180,0);
        gradient.setColorAt(0,Qt::transparent);
        gradient.setColorAt(0.5,QColor("#334858"));
        gradient.setColorAt(1,Qt::transparent);
        painter.setPen(QPen(gradient,1.5));
        for (int x=-180; x<=180; x+=12)
            for (int y=-72; y<=12; y+=12) painter.drawPoint(x,y);
        gradient.setColorAt(0.5,QColor("#76e3be"));
        painter.setPen(QPen(gradient,2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        const QPoint line[] = {{-180,-30},{-64,-30},{-64,-48},{-42,-48},{-42,-30},
                               {-17,-30},{-17,-62},{10,-62},{10,-30},{28,-30},
                               {28,-48},{54,-48},{54,-30},{180,-30}};
        painter.drawPolyline(line,int(std::size(line)));
        auto font = this->font();
        font.setFamily(parentWidget()->font().family());
        font.setPixelSize(16);
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(QColor("#b6c6d9"));
        painter.drawText(QRect(-220,22,440,26),Qt::AlignCenter,"等待通信数据");
        font.setPixelSize(13);
        font.setBold(false);
        painter.setFont(font);
        painter.setPen(QColor("#8493aa"));
        painter.drawText(QRect(-250,53,500,24),Qt::AlignCenter,"收发记录将在这里实时显示");
    }
};
}

Monitor::Monitor()
{
    setAttribute(Qt::WA_StyledBackground);
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(0);
    auto tools = new QHBoxLayout;
    tools->setContentsMargins(16,11,10,11);
    tools->setSpacing(11);
    layout->addLayout(tools);
    auto symbol = new QLabel;
    symbol->setPixmap(Theme::icon(Theme::Terminal).pixmap(19,19));
    tools->addWidget(symbol);
    auto title = new QLabel("监视器");
    title->setObjectName("heading");
    tools->addWidget(title);
    tools->addStretch();
    auto option = [tools](QString label, bool on = true) {
        auto box = new QCheckBox(label);
        box->setChecked(on);
        tools->addWidget(box);
        return box;
    };
    auto formats = new QHBoxLayout;
    formats->setSpacing(0);
    auto text = new QPushButton("文本");
    hex = new QPushButton("HEX");
    for (auto button : {text,hex}) {
        button->setCheckable(true);
        button->setAutoExclusive(true);
        formats->addWidget(button);
    }
    text->setObjectName("textMode");
    hex->setObjectName("hexMode");
    hex->setChecked(true);
    tools->addLayout(formats);
    stamp = option("时间戳");
    color = option("ANSI 彩色");
    color->setToolTip("取消 HEX 后按报文中的 ANSI 颜色控制码显示文字");
    color->setEnabled(!hex->isChecked());
    connect(hex,&QPushButton::toggled,color,&QCheckBox::setDisabled);
    connect(hex,&QPushButton::toggled,this,[this] { streams.clear(); });
    auto wrap = option("自动换行");
    follow = option("跟随");
    pause = new QPushButton;
    pause->setCheckable(true);
    pause->setObjectName("tool");
    pause->setAutoExclusive(false);
    pause->setToolTip("暂停显示");
    pause->setIcon(Theme::icon(Theme::Pause,"#b6c5d9"));
    connect(pause,&QPushButton::toggled,this,[this](bool paused) {
        pause->setIcon(Theme::icon(paused ? Theme::Play : Theme::Pause,"#b6c5d9"));
        pause->setToolTip(paused ? "恢复显示" : "暂停显示");
    });
    tools->addWidget(pause);
    auto clear = new QPushButton;
    clear->setToolTip("清屏");
    clear->setObjectName("tool");
    clear->setIcon(Theme::icon(Theme::Clear,"#a7b6ca"));
    tools->addWidget(clear);
    console = new Console;
    console->setObjectName("console");
    console->setReadOnly(true);
    console->setMaximumBlockCount(2000);
    auto font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
#ifdef Q_OS_WIN
    font.setFamily("Consolas");
#endif
    font.setPointSize(11);
    console->setFont(font);
    layout->addWidget(console,1);
    counts = new QLabel;
    counts->setObjectName("stats");
    auto status = new QHBoxLayout;
    status->setContentsMargins(17,11,17,11);
    status->addWidget(counts);
    status->addStretch();
    auto legend = new QLabel("IN  转发接收     OUT  转发发送");
    legend->setObjectName("muted");
    status->addWidget(legend);
    layout->addLayout(status);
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
    counts->clear();
    rx = tx = skipped = 0;
    rows.clear();
    queued = 0;
    console->clear();
}

void Monitor::add(const QDateTime &time, const QString &direction, const QByteArray &bytes)
{
    if (direction == "RX" || direction == "RAW") rx += bytes.size();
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
    if (!rows.isEmpty() || displayGap || counts->text().isEmpty())
        counts->setText(QString("<b style='color:#74dfbd'>↓ RX</b> &nbsp;%1 B &nbsp;&nbsp;&nbsp;&nbsp; "
                                "<b style='color:#ffca78'>↑ TX</b> &nbsp;%2 B &nbsp;&nbsp;&nbsp;&nbsp; "
                                "省略 %3 条").arg(rx).arg(tx).arg(skipped));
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
                      r.direction == "IN" ? "#c6acff" : r.direction == "RAW" ? "#ef938e" : "#81beff";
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
