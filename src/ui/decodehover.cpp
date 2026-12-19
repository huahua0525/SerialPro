#include "decodehover.h"
#include <QGuiApplication>
#include <QMouseEvent>
#include <QScreen>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextLayout>

namespace {
// Block ownership retires the shared result with its packet, without interning
// a unique tooltip string in QTextDocument's permanent character format table.
struct PacketResult : QTextBlockUserData {
    explicit PacketResult(const QString &value) : text(value) {}
    QString text;
};
}

DecodeHover::DecodeHover()
{
    viewport()->setMouseTracking(true);
    delay.setSingleShot(true);
    delay.setInterval(400);
    connect(&delay,&QTimer::timeout,this,&DecodeHover::showResult);
    connect(this,&QPlainTextEdit::textChanged,this,[this] {
        if (!hovered.isEmpty() && resultAt(hoverPoint).constData() != hovered.constData())
            hideResult();
    });
}

void DecodeHover::attach(QTextBlock block, const QTextBlock &last, const QString &result)
{
    while (block.isValid()) {
        if (!block.userData()) block.setUserData(new PacketResult(result));
        if (block == last) break;
        block = block.next();
    }
}

QString DecodeHover::resultAt(QPoint point) const
{
    auto cursor = cursorForPosition(point);
    auto block = cursor.block();
    auto result = dynamic_cast<PacketResult *>(block.userData());
    if (!result) return {};
    const auto pos = point - blockBoundingGeometry(block).translated(contentOffset()).topLeft();
    auto layout = block.layout();
    auto line = layout->lineForTextPosition(cursor.positionInBlock());
    if (!line.isValid()) return {};
    // A cursor at a soft wrap can belong to the start of the following line.
    if (pos.y() < line.y() && line.lineNumber() > 0)
        line = layout->lineAt(line.lineNumber()-1);
    if (!line.naturalTextRect().contains(pos)) return {};
    const int index = line.xToCursor(pos.x(),QTextLine::CursorOnCharacter);
    if (index < 0 || index >= block.length()-1) return {};
    cursor.setPosition(block.position()+index+1);
    return cursor.charFormat().fontUnderline() ? result->text : QString();
}

void DecodeHover::hideResult()
{
    delay.stop();
    hovered.clear();
    if (bubble) bubble->hide();
}

void DecodeHover::showResult()
{
    if (hovered.isEmpty() || !isVisible() || resultAt(hoverPoint).constData() != hovered.constData()) {
        hideResult();
        return;
    }
    if (!bubble) {
        bubble = new QPlainTextEdit(this);
        bubble->setWindowFlags(Qt::ToolTip | Qt::WindowDoesNotAcceptFocus);
        bubble->setObjectName("decodeBubble");
        bubble->setAttribute(Qt::WA_DontShowOnScreen,window()->testAttribute(Qt::WA_DontShowOnScreen));
        bubble->setAttribute(Qt::WA_ShowWithoutActivating);
        bubble->setAttribute(Qt::WA_TransparentForMouseEvents);
        bubble->setReadOnly(true);
        bubble->setFont(font());
        bubble->setStyleSheet("QPlainTextEdit#decodeBubble { background:#19242e; color:#9bf1d6;"
                              "border:1px solid #417866; border-radius:8px; padding:9px 12px; }");
    }
    const QPoint anchor = viewport()->mapToGlobal(hoverPoint);
    auto screen = QGuiApplication::screenAt(anchor);
    const auto bounds = (screen ? screen : this->screen())->availableGeometry().adjusted(6,6,-6,-6);
    const auto metrics = bubble->fontMetrics();
    const int maxWidth = qMin(640,bounds.width());
    const int maxHeight = qMin(460,bounds.height()/2);
    int width = 200, lines = 0;
    QString display;
    display.reserve(hovered.size());
    for (qsizetype start = 0; start < hovered.size();) {
        auto end = hovered.indexOf('\n',start);
        if (end < 0) end = hovered.size();
        do {
            auto count = qMin<qsizetype>(end-start,1024);
            if (start+count < end && hovered.at(start+count-1).isHighSurrogate()) ++count;
            auto part = QStringView(hovered).mid(start,count);
            if (lines++) display += '\n';
            display += part;
            if (width < maxWidth) width = qMax(width,metrics.horizontalAdvance(part.toString())+56);
            start += count;
        } while (start < end);
        ++start;
    }
    bubble->resize(qMin(width,maxWidth),maxHeight);
    bubble->setPlainText(display);
    bubble->resize(bubble->width(),qMin(maxHeight,36+metrics.lineSpacing()*bubble->document()->lineCount()));
    auto x = qBound(bounds.left(),anchor.x()+12,bounds.right()-bubble->width()+1);
    auto y = anchor.y()+20;
    if (y+bubble->height() > bounds.bottom()) y = anchor.y()-bubble->height()-12;
    bubble->move(x,qMax(y,bounds.top()));
    bubble->show();
}

bool DecodeHover::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::MouseMove) {
        auto mouse = static_cast<QMouseEvent *>(event);
        hoverPoint = mouse->pos();
        auto text = mouse->buttons() ? QString() : resultAt(hoverPoint);
        if (text.constData() != hovered.constData()) {
            hideResult();
            hovered = text;
            if (!hovered.isEmpty()) delay.start();
        }
    } else if (event->type() == QEvent::Leave || event->type() == QEvent::Hide ||
               event->type() == QEvent::MouseButtonPress || event->type() == QEvent::Resize) {
        hideResult();
    } else if (event->type() == QEvent::Wheel && bubble && bubble->isVisible() &&
               bubble->verticalScrollBar()->maximum() > 0) {
        QCoreApplication::sendEvent(bubble->viewport(),event);
        return true;
    }
    return QPlainTextEdit::viewportEvent(event);
}

void DecodeHover::scrollContentsBy(int dx, int dy)
{
    hideResult();
    QPlainTextEdit::scrollContentsBy(dx,dy);
}
