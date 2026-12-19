#pragma once
#include <QPlainTextEdit>
#include <QTimer>

class DecodeHover : public QPlainTextEdit {
public:
    DecodeHover();
    static void attach(QTextBlock block, const QTextBlock &last, const QString &result);
protected:
    bool viewportEvent(QEvent *event) override;
    void scrollContentsBy(int dx, int dy) override;
private:
    QString resultAt(QPoint point) const;
    void hideResult();
    void showResult();
    QTimer delay;
    QPoint hoverPoint;
    QString hovered;
    QPlainTextEdit *bubble = nullptr;
};
