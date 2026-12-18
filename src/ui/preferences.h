#pragma once
#include <QSettings>
#include <QTimer>

class QComboBox;
class QSpinBox;
class QLineEdit;
class QAbstractButton;

class Preferences : public QObject {
    Q_OBJECT
public:
    explicit Preferences(const QString &path);
    void bind(const QString &key, QComboBox *box);
    void bind(const QString &key, QSpinBox *spin);
    void bind(const QString &key, QLineEdit *edit);
    void bind(const QString &key, QAbstractButton *button);
    void restoreWindow(QWidget *window);
    void saveWindow(QWidget *window);
    QVariant value(const QString &key) const;
    void store(const QString &key, const QVariant &value);
    void flush();
signals:
    void problem(QString message);
private:
    QSettings file;
    QVariantMap pending;
    QTimer timer;
};
