#pragma once
#include <QPlainTextEdit>
#include <QTimer>

class ResultBubble;

class DecodeHover : public QPlainTextEdit {
public:
    DecodeHover();
    static void attach(QTextBlock block, const QTextBlock &last, const QString &result);
protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void scrollContentsBy(int dx, int dy) override;
private:
    QString resultAt(QPoint point) const;
    void hideResult();
    void showResult();
    void leaveResult();
    QTimer delay, dismiss;
    bool insideBubble = false, insideConsole = false;
    QPoint hoverPoint;
    QString hovered;
    ResultBubble *bubble = nullptr;
};
