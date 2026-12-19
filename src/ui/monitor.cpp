#include "monitor.h"
#include "decodedialog.h"
#include "decodehover.h"
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include "theme.h"
#include "preferences.h"
#include <QPainter>
#include <QElapsedTimer>
#include <QMimeData>
#include <QTextBlock>
#include <QPlainTextEdit>
#include <algorithm>
#include <utility>
#include <QBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollBar>
#include <QTimer>
#include <QFontDatabase>

namespace {
constexpr int softBreak = 1;
class Console : public DecodeHover {
public:
    Console()
    {
        // Qt normally invalidates only the edited lines, not the centered illustration.
        connect(this,&QPlainTextEdit::textChanged,this,[this] {
            const bool empty = document()->isEmpty();
            if (empty == waiting) return;
            waiting = empty;
            viewport()->update();
        });
    }
private:
    bool waiting = true;
protected:
    QMimeData *createMimeDataFromSelection() const override
    {
        // Omit layout-only line breaks when copying a long payload.
        const auto cursor = textCursor();
        const int start = cursor.selectionStart(), end = cursor.selectionEnd();
        QString result;
        result.reserve(end-start);
        for (auto block = document()->findBlock(start); block.isValid() && block.position() < end;
             block = block.next()) {
            const int first = std::max(0,start-block.position());
            const int last = std::min(block.length()-1,end-block.position());
            result += block.text().mid(first,last-first);
            if (block.position()+block.length() <= end && block.userState() != softBreak)
                result += '\n';
        }
        auto data = new QMimeData;
        data->setText(result);
        return data;
    }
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
    tools->setSpacing(7);
    layout->addLayout(tools);
    auto symbol = new QLabel;
    symbol->setPixmap(Theme::icon(Theme::Terminal).pixmap(19,19));
    tools->addWidget(symbol);
    auto title = new QLabel("监视器");
    title->setObjectName("heading");
    tools->addWidget(title);
    tools->addStretch();
    auto option = [tools](QString label) {
        auto box = new QPushButton(label);
        box->setObjectName("filter");
        box->setCheckable(true);
        box->setChecked(true);
        tools->addWidget(box);
        return box;
    };
    auto formats = new QHBoxLayout;
    formats->setSpacing(0);
    text = new QPushButton("文本");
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
    tools->addSpacing(7);
    stamp = option("时间戳");
    color = option("ANSI 彩色");
    color->setToolTip("切换至文本后按报文中的 ANSI 颜色控制码显示文字");
    color->setEnabled(!hex->isChecked());
    connect(hex,&QPushButton::toggled,color,&QPushButton::setDisabled);
    connect(hex,&QPushButton::toggled,this,[this] {
        if (offset) resetStreams = true;
        else streams.clear();
    });
    wrap = option("自动换行");
    follow = option("跟随");
    auto divider = new QWidget;
    divider->setFixedSize(1,18);
    divider->setObjectName("divider");
    tools->addWidget(divider);
    pause = new QPushButton;
    pause->setCheckable(true);
    pause->setObjectName("tool");
    pause->setAutoExclusive(false);
    pause->setToolTip("暂停显示");
    pause->setIcon(Theme::icon(Theme::Pause,"#b6c5d9"));
    connect(pause,&QPushButton::toggled,this,[this](bool paused) {
        {
            std::lock_guard lock(queueMutex);
            this->paused = paused;
        }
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
    console->setUndoRedoEnabled(false);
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
    status->addWidget(counts,1);
    routeCounts = new QLabel;
    routeCounts->setObjectName("muted");
    status->addWidget(routeCounts);
    decodeButton = new QPushButton("报文解析");
    decodeButton->setObjectName("filter");
    status->addSpacing(8);
    status->addWidget(decodeButton);
    connect(decodeButton,&QPushButton::clicked,this,[this] {
        DecodeDialog dialog(this,decoding);
        if (dialog.exec() != QDialog::Accepted) return;
        decoding = dialog.settings();
        applyDecoder();
        if (preferences) DecodeDialog::save(*preferences,decoding);
    });
    layout->addLayout(status);
    connect(clear,&QPushButton::clicked,this,[this] {
        clearDisplay();
        std::lock_guard lock(queueMutex);
        firstRow = true;
        displayGap = false;
        rows.clear();
        queued = 0;
    });
    connect(wrap,&QPushButton::toggled,this,[this](bool on) {
        console->setLineWrapMode(on ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    });
    continuation = new QTimer(this);
    continuation->setSingleShot(true);
    connect(continuation,&QTimer::timeout,this,&Monitor::render);
    auto refresh = new QTimer(this);
    connect(refresh,&QTimer::timeout,this,&Monitor::render);
    refresh->start(50);
    render();
}

void Monitor::bindSettings(Preferences &preferences)
{
    this->preferences = &preferences;
    decoding = DecodeDialog::restore(preferences);
    applyDecoder();
    preferences.bind("display/text",text);
    preferences.bind("display/timestamp",stamp);
    preferences.bind("display/ansi",color);
    preferences.bind("display/wrap",wrap);
    preferences.bind("display/follow",follow);
}

void Monitor::applyDecoder()
{
    decoder.reset();
    decodeButton->setText("报文解析");
    decodeButton->setToolTip("配置自定义字段或导入 .proto");
    if (decoding.mode == DecodeSettings::Off) return;
    auto next = std::make_shared<Decoder>(decoding);
    if (!next->error().isEmpty()) {
        decodeButton->setText("解析异常");
        decodeButton->setToolTip(next->error());
        return;
    }
    decoder = next;
    decodeButton->setText(decoding.mode == DecodeSettings::Fields ? "字段解析" : "Protobuf");
    decodeButton->setToolTip(decoding.direction + " · " +
        (decoding.mode == DecodeSettings::Fields ? decoding.rules : decoding.message));
}

void Monitor::clearDisplay()
{
    continuation->stop();
    delete decodeJob;
    decodeJob = nullptr;
    batch.clear();
    offset = removedBlocks = 0;
    gapAfterBatch = resetStreams = false;
    packetStarts.clear();
    streams.clear();
    console->clear();
}

void Monitor::reset()
{
    clearDisplay();
    counts->clear();
    {
        std::lock_guard lock(queueMutex);
        rx = tx = incoming = outgoing = skipped = 0;
        rows.clear();
        queued = 0;
        firstRow = true;
        displayGap = false;
    }
    render();
}

void Monitor::add(const QDateTime &time, const QString &direction, const QByteArray &bytes, const QString &endpoint)
{
    // Called on the I/O thread. Only touch the bounded queue, never a widget.
    std::lock_guard lock(queueMutex);
    if (direction == "RX" || direction == "RAW") rx += bytes.size();
    if (direction == "TX") tx += bytes.size();
    if (direction == "IN") incoming += bytes.size();
    if (direction == "OUT") outgoing += bytes.size();
    if (paused || rows.size() >= 200 || queued >= 8*1024*1024) {
        displayGap = true;
        ++skipped;
        return;
    }
    if (firstRow) {
        firstRow = false;
        QMetaObject::invokeMethod(this,&Monitor::render,Qt::QueuedConnection);
    }
    queued += bytes.size();
    rows.append({time,direction,bytes,endpoint,{},{}});
}

void Monitor::insertHeader(QTextCursor &cursor, const QColor &accent)
{
    const auto &r = batch.constFirst();
    if (cursor.position()) {
        if (!cursor.atBlockStart()) cursor.insertBlock();
        cursor.insertBlock();
    }
    const bool send = r.direction == "TX" || r.direction == "OUT";
    const QString action = r.direction == "RAW" ? "RAW" : send ? "SEND" : "RECV";
    packetStarts.append(removedBlocks + cursor.blockNumber());
    QString encoding = "HEX";
    if (!packetHex) {
        bool ascii = std::all_of(r.bytes.cbegin(),r.bytes.cend(),[](unsigned char c){ return c < 128; });
        encoding = ascii ? "ASCII" : "UTF-8";
    }
    QTextCharFormat meta;
    meta.setForeground(QColor("#92a4bb"));
    meta.setProperty(QTextFormat::FontPixelSize,14);
    if (stamp->isChecked())
        cursor.insertText(r.time.toString("[yyyy-MM-dd HH:mm:ss.zzz]"),meta);
    cursor.insertText("# ",meta);
    QTextCharFormat highlight = meta;
    highlight.setForeground(accent);
    cursor.insertText(action,highlight);
    cursor.insertText(QString(" %1/%2 %3 ").arg(encoding).arg(r.bytes.size()).arg(send ? "to" : "from"),meta);
    cursor.insertText(r.endpoint,highlight);
    cursor.insertText(send ? " >>>" : " <<<",meta);
    cursor.insertBlock();
}

void Monitor::trimHistory()
{
    // Keep whole packets intersecting the last 2000 blocks, including an oversized packet.
    auto doc = console->document();
    const auto cutoff = removedBlocks + doc->blockCount() - 2000;
    while (packetStarts.size() > 1 && packetStarts.at(1) <= cutoff)
        packetStarts.removeFirst();
    if (packetStarts.first() == removedBlocks) return;
    QTextCursor trim(doc);
    trim.setPosition(doc->findBlockByNumber(packetStarts.first()-removedBlocks).position(),
                     QTextCursor::KeepAnchor);
    trim.removeSelectedText();
    removedBlocks = packetStarts.first();
}

void Monitor::render()
{
    if (decodeJob) return;
    if (batch.isEmpty()) {
        std::unique_lock lock(queueMutex);
        batch.swap(rows);
        queued = 0;
        gapAfterBatch = std::exchange(displayGap,false);
        const auto received = rx, sent = tx, inBytes = incoming, outBytes = outgoing, omitted = skipped;
        lock.unlock();
        if (!batch.isEmpty() || gapAfterBatch || counts->text().isEmpty()) {
            counts->setText(QString("主串口 &nbsp;&nbsp; <b style='color:#74dfbd'>↓ RX</b> &nbsp;%1 B "
                                    "&nbsp;&nbsp;&nbsp; <b style='color:#91bbff'>↑ TX</b> &nbsp;%2 B")
                            .arg(received).arg(sent));
            routeCounts->setText(QString("转发端 &nbsp;&nbsp; <b style='color:#c6acff'>↓ IN</b> &nbsp;%1 B "
                                         "&nbsp;&nbsp;&nbsp; <b style='color:#ffca78'>↑ OUT</b> &nbsp;%2 B"
                                         "&nbsp;&nbsp;&nbsp;&nbsp; 省略 %3 条")
                                 .arg(inBytes).arg(outBytes).arg(omitted));
        }
        if (batch.isEmpty()) {
            if (gapAfterBatch) streams.clear();
            return;
        }
        if (decoder) {
            // Only one display batch in flight. No worker touches widgets or the I/O queue.
            auto job = new QFutureWatcher<QList<Row>>(this);
            decodeJob = job;
            connect(job,&QFutureWatcherBase::finished,this,[this,job] {
                batch = job->result();
                decodeJob = nullptr;
                job->deleteLater();
                render();
            });
            job->setFuture(QtConcurrent::run([parser=decoder,work=std::move(batch)]() mutable {
                for (auto &row : work)
                    if (parser->accepts(row.direction)) row.decoded = parser->decode(row.bytes,&row.ranges);
                return std::move(work);
            }));
            return;
        }
    }
    QElapsedTimer elapsed;
    elapsed.start();
    QTextCursor cursor(console->document());
    cursor.movePosition(QTextCursor::End);
    auto scroll = console->verticalScrollBar();
    int before = scroll->value();
    cursor.beginEditBlock();
    qsizetype budget = 32768;
    do {
        const Row &r = batch.constFirst();
        const QColor accent(r.direction == "RX" ? "#74dfbd" : r.direction == "TX" ? "#91bbff" :
                            r.direction == "IN" ? "#c6acff" : r.direction == "OUT" ? "#ffca78" : "#ef938e");
        if (!offset) {
            packetHex = hex->isChecked();
            packetColor = color->isChecked();
            insertHeader(cursor,accent);
        }
        // Bound the cost of laying out unbroken lines without cutting the packet.
        qsizetype size = std::min<qsizetype>(packetHex ? 4096 : 8192,r.bytes.size()-offset);
        if (!packetHex && offset+size < r.bytes.size() && r.bytes.at(offset+size-1) == '\r'
            && r.bytes.at(offset+size) == '\n') ++size;
        if (size && offset && !cursor.atBlockStart() && (packetHex || cursor.positionInBlock() >= 8192)) {
            auto previous = cursor.block();
            cursor.insertBlock();
            previous.setUserState(softBreak);
        }
        const auto end = offset+size;
        auto span = std::lower_bound(r.ranges.cbegin(),r.ranges.cend(),offset,
                                     [](auto range,auto pos) { return range.end <= pos; });
        AnsiColor *stream = nullptr;
        if (!packetHex) {
            const QString key = r.direction + "/" + r.endpoint;
            stream = streams.object(key);
            if (!stream) {
                stream = new AnsiColor;
                streams.insert(key,stream);
            }
        }
        while (offset < end) {
            const bool marked = span != r.ranges.cend() && span->begin <= offset;
            auto next = span == r.ranges.cend() ? end : std::min(end,marked ? span->end : span->begin);
            if (!packetHex && next < end && r.bytes.at(next-1) == '\r' && r.bytes.at(next) == '\n') ++next;
            const auto bytes = r.bytes.mid(offset,next-offset);
            const auto first = cursor.block();
            if (packetHex) {
                QTextCharFormat format;
                format.setForeground(accent);
                if (marked) format.setFontUnderline(true);
                auto encoded = bytes.toHex(' ').toUpper();
                const bool separate = next < r.bytes.size() && marked && next == span->end;
                if (next < r.bytes.size() && !separate) encoded += ' ';
                cursor.insertText(QString::fromLatin1(encoded),format);
                if (separate) {
                    format.setFontUnderline(false);
                    cursor.insertText(" ",format);
                }
            } else {
                stream->insert(cursor,bytes,packetColor,accent,marked);
            }
            if (marked) DecodeHover::attach(first,cursor.block(),r.decoded);
            offset = next;
            while (span != r.ranges.cend() && span->end <= offset) ++span;
        }
        budget -= size;
        if (offset == r.bytes.size()) {
            if (r.ranges.isEmpty() && r.decoded.startsWith("解析失败")) {
                cursor.insertBlock();
                QTextCharFormat format;
                format.setForeground(QColor("#f3b879"));
                cursor.insertText(r.decoded,format);
            }
            offset = 0;
            batch.removeFirst();
            if (std::exchange(resetStreams,false)) streams.clear();
        }
    } while (!batch.isEmpty() && budget > 0 && elapsed.elapsed() < 5);
    cursor.endEditBlock();
    trimHistory();
    if (!batch.isEmpty()) continuation->start(1);
    else if (gapAfterBatch) streams.clear();
    scroll->setValue(follow->isChecked() ? scroll->maximum() : before);
}
