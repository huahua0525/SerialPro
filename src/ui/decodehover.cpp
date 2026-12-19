#include "decodehover.h"
#include <QApplication>
#include <QBoxLayout>
#include <QClipboard>
#include <QLabel>
#include "resulttext.h"
#include <QPushButton>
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

class ResultBubble : public QFrame {
public:
    ResultText *editor = new ResultText;
    QPushButton *copy = new QPushButton("复制全部");

    explicit ResultBubble(QWidget *parent) : QFrame(parent,Qt::Tool | Qt::FramelessWindowHint)
    {
        setAttribute(Qt::WA_DontShowOnScreen,parent->window()->testAttribute(Qt::WA_DontShowOnScreen));
        setAttribute(Qt::WA_ShowWithoutActivating);
        setObjectName("resultPanel");
        setStyleSheet(R"(
            #resultPanel { background:#19242e; border:1px solid #417866; border-radius:8px; }
            #resultTitle { color:#a4bace; font-weight:600; }
            #copyResult { background:#203d3c; color:#94eacb; padding:4px 10px;
                          border:1px solid #345b54; border-radius:5px; }
            #copyResult:hover { background:#2b514b; }
            #decodeBubble { background:transparent; color:#9bf1d6; border:none; padding:0;
                            selection-background-color:#316c85; selection-color:white; }
        )");
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(12,9,12,10);
        layout->setSpacing(6);
        auto header = new QHBoxLayout;
        auto title = new QLabel("解析结果");
        title->setObjectName("resultTitle");
        header->addWidget(title);
        header->addStretch();
        copy->setObjectName("copyResult");
        copy->setFocusPolicy(Qt::NoFocus);
        header->addWidget(copy);
        layout->addLayout(header);
        editor->setObjectName("decodeBubble");
        editor->setFont(parent->font());
        layout->addWidget(editor);
        connect(copy,&QPushButton::clicked,this,[this] {
            QGuiApplication::clipboard()->setText(editor->fullText());
            copy->setText("已复制");
        });
    }
};

DecodeHover::DecodeHover()
{
    viewport()->setMouseTracking(true);
    delay.setSingleShot(true);
    delay.setInterval(400);
    connect(&delay,&QTimer::timeout,this,&DecodeHover::showResult);
    dismiss.setSingleShot(true);
    dismiss.setInterval(320);
    connect(&dismiss,&QTimer::timeout,this,[this] {
        if (insideBubble) return;
        if (QApplication::activePopupWidget() || QApplication::mouseButtons()) {
            dismiss.start();
            return;
        }
        hideResult();
        if (insideConsole) {
            hovered = resultAt(hoverPoint);
            if (!hovered.isEmpty()) delay.start();
        }
    });
    connect(this,&QPlainTextEdit::textChanged,this,[this] {
        if (document()->isEmpty()) hideResult();
        else if (!insideBubble && !dismiss.isActive() && !hovered.isEmpty() && resultAt(hoverPoint).constData() != hovered.constData())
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
    dismiss.stop();
    insideBubble = false;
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
        bubble = new ResultBubble(this);
        bubble->installEventFilter(this);
    }
    bubble->copy->setText("复制全部");
    auto editor = bubble->editor;
    editor->setResult(hovered);
    const QPoint anchor = viewport()->mapToGlobal(hoverPoint);
    auto screen = QGuiApplication::screenAt(anchor);
    const auto bounds = (screen ? screen : this->screen())->availableGeometry().adjusted(6,6,-6,-6);
    const auto metrics = editor->fontMetrics();
    const int maxWidth = qMin(640,bounds.width());
    const int maxHeight = qMin(460,bounds.height()/2);
    bubble->resize(qMin(editor->preferredWidth(),maxWidth),maxHeight);
    bubble->resize(bubble->width(),qMin(maxHeight,64+metrics.lineSpacing()*editor->document()->lineCount()));
    auto x = qBound(bounds.left(),anchor.x()+12,bounds.right()-bubble->width()+1);
    auto y = anchor.y()+20;
    if (y+bubble->height() > bounds.bottom()) y = anchor.y()-bubble->height()-12;
    bubble->move(x,qMax(y,bounds.top()));
    bubble->show();
}

void DecodeHover::leaveResult()
{
    if (!bubble || !bubble->isVisible()) hideResult();
    else if (!insideBubble && !dismiss.isActive()) dismiss.start();
}

bool DecodeHover::eventFilter(QObject *object, QEvent *event)
{
    if (object == bubble) {
        if (event->type() == QEvent::Enter) {
            insideBubble = true;
            dismiss.stop();
        } else if (event->type() == QEvent::Leave) {
            insideBubble = false;
            leaveResult();
        }
    }
    return QPlainTextEdit::eventFilter(object,event);
}

bool DecodeHover::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::MouseMove) {
        auto mouse = static_cast<QMouseEvent *>(event);
        insideConsole = true;
        hoverPoint = mouse->pos();
        auto text = mouse->buttons() ? QString() : resultAt(hoverPoint);
        if (text.constData() == hovered.constData()) {
            dismiss.stop();
        } else if (bubble && bubble->isVisible()) {
            leaveResult();
        } else {
            hideResult();
            hovered = text;
            if (!hovered.isEmpty()) delay.start();
        }
    } else if (event->type() == QEvent::Leave) {
        insideConsole = false;
        leaveResult();
    } else if (event->type() == QEvent::Hide || event->type() == QEvent::MouseButtonPress ||
               event->type() == QEvent::Resize) {
        hideResult();
    } else if (event->type() == QEvent::Wheel && bubble && bubble->isVisible() &&
               bubble->editor->verticalScrollBar()->maximum() > 0) {
        QCoreApplication::sendEvent(bubble->editor->viewport(),event);
        return true;
    }
    return QPlainTextEdit::viewportEvent(event);
}

void DecodeHover::scrollContentsBy(int dx, int dy)
{
    if (!insideBubble && !dismiss.isActive()) hideResult();
    QPlainTextEdit::scrollContentsBy(dx,dy);
}
