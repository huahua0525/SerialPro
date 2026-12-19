#include "resulttext.h"
#include <QFontDatabase>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QTextBlock>
#include <algorithm>

ResultText::ResultText()
{
    setReadOnly(true);
    setUndoRedoEnabled(false);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    viewport()->setMouseTracking(true);
}

void ResultText::setResult(const QString &value)
{
    source = value;
    closingLines.clear();
    collapsed.clear();
    // The decoder emits one JSON member per line, with embedded newlines escaped.
    if (source.startsWith("{\n")) {
        QList<int> stack;
        for (int start=0; start<source.size();) {
            int end = source.indexOf('\n',start);
            if (end < 0) end = source.size();
            const auto line = QStringView(source).mid(start,end-start).trimmed();
            if (line.endsWith('{') || line.endsWith('[')) stack.append(start);
            else if ((line.startsWith('}') || line.startsWith(']')) && !stack.isEmpty()) {
                const int open = stack.takeLast();
                if (open != 0) closingLines.insert(open,start);
            }
            start = end+1;
        }
    }
    render();
}

void ResultText::render()
{
    nodes.clear();
    softBreaks.clear();
    visibleText.clear();
    QString display;
    int block = 0;
    widthHint = 240;
    const auto metrics = fontMetrics();
    for (int start=0; start<source.size();) {
        int end = source.indexOf('\n',start);
        if (end < 0) end = source.size();
        QString line = source.mid(start,end-start);
        if (closingLines.contains(start)) {
            nodes.insert(block,start);
            if (collapsed.contains(start)) {
                const int close = closingLines.value(start);
                end = source.indexOf('\n',close);
                if (end < 0) end = source.size();
                line += " … "+source.mid(close,end-close).trimmed();
            }
        }
        if (block) visibleText += '\n';
        visibleText += line;
        // Keep long values cheap to lay out without adding breaks to copied text.
        for (int pos=0; pos<line.size();) {
            if (block++) display += '\n';
            int count = qMin<int>(1024,line.size()-pos);
            if (pos+count < line.size() && line.at(pos+count-1).isHighSurrogate()) ++count;
            auto part = QStringView(line).mid(pos,count);
            display += part;
            if (widthHint < 640) widthHint = qMax(widthHint,metrics.horizontalAdvance(part.toString())+56);
            pos += count;
            if (pos < line.size()) softBreaks.append(display.size());
        }
        start = end+1;
    }
    setPlainText(display);
}

QRect ResultText::arrowRect(const QTextBlock &block) const
{
    if (!nodes.contains(block.blockNumber())) return {};
    QTextCursor cursor(block);
    int pos = block.position();
    while (document()->characterAt(pos) == ' ') ++pos;
    cursor.setPosition(pos);
    auto rect = cursorRect(cursor);
    return QRect(qMax(0,rect.left()-17),rect.top(),16,rect.height());
}

void ResultText::paintEvent(QPaintEvent *event)
{
    QPlainTextEdit::paintEvent(event);
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor("#83b8d3"),1.7,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    for (auto block=firstVisibleBlock(); block.isValid(); block=block.next()) {
        if (blockBoundingGeometry(block).translated(contentOffset()).top() > event->rect().bottom()) break;
        const auto rect = arrowRect(block);
        if (rect.isEmpty() || !event->rect().intersects(rect)) continue;
        painter.save();
        painter.translate(rect.center());
        if (collapsed.contains(nodes.value(block.blockNumber()))) painter.rotate(-90);
        const QPoint arrow[] = {{-4,-2},{0,2},{4,-2}};
        painter.drawPolyline(arrow,3);
        painter.restore();
    }
}

void ResultText::mousePressEvent(QMouseEvent *event)
{
    auto block = cursorForPosition(event->pos()).block();
    if (event->button() == Qt::LeftButton && arrowRect(block).contains(event->pos())) {
        const int start = nodes.value(block.blockNumber());
        const int scroll = verticalScrollBar()->value();
        if (!collapsed.remove(start)) collapsed.insert(start);
        render();
        verticalScrollBar()->setValue(scroll);
        event->accept();
        return;
    }
    QPlainTextEdit::mousePressEvent(event);
}

void ResultText::mouseMoveEvent(QMouseEvent *event)
{
    QPlainTextEdit::mouseMoveEvent(event);
    const bool hit = arrowRect(cursorForPosition(event->pos()).block()).contains(event->pos());
    viewport()->setCursor(hit ? Qt::PointingHandCursor : Qt::IBeamCursor);
}

QMimeData *ResultText::createMimeDataFromSelection() const
{
    auto original = [this](int index) {
        const auto first = softBreaks.cbegin();
        return index - (std::lower_bound(first,softBreaks.cend(),index)-first);
    };
    auto cursor = textCursor();
    auto start = original(cursor.selectionStart());
    auto data = new QMimeData;
    data->setText(visibleText.mid(start,original(cursor.selectionEnd())-start));
    return data;
}
