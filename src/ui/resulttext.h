#pragma once
#include <QPlainTextEdit>
#include <QSet>

class ResultText : public QPlainTextEdit {
public:
    ResultText();
    void setResult(const QString &value);
    const QString &fullText() const { return source; }
    int preferredWidth() const { return widthHint; }
protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    QMimeData *createMimeDataFromSelection() const override;
private:
    void render();
    QRect arrowRect(const QTextBlock &block) const;
    QString source, visibleText;
    QHash<int,int> closingLines, nodes;
    QSet<int> collapsed;
    QList<int> softBreaks;
    int widthHint = 0;
};
