#include "preferences.h"
#include <QAbstractButton>
#include <QComboBox>
#include <QLineEdit>
#include <QSpinBox>

Preferences::Preferences(const QString &path) : file(path,QSettings::IniFormat)
{
    timer.setSingleShot(true);
    timer.setInterval(350);
    connect(&timer,&QTimer::timeout,this,&Preferences::flush);
}

QVariant Preferences::value(const QString &key) const
{
    return pending.contains(key) ? pending.value(key) : file.value(key);
}

void Preferences::store(const QString &key, const QVariant &value)
{
    pending.insert(key,value);
    timer.start();
}

void Preferences::flush()
{
    timer.stop();
    if (pending.isEmpty()) return;
    for (auto it = pending.cbegin(); it != pending.cend(); ++it)
        file.setValue(it.key(),it.value());
    file.sync();
    if (file.status() != QSettings::NoError) {
        emit problem("无法保存配置 " + file.fileName());
        return;
    }
    pending.clear();
}

void Preferences::bind(const QString &key, QComboBox *box)
{
    bool ok;
    const int index = value(key).toInt(&ok);
    if (ok && index >= 0 && index < box->count()) box->setCurrentIndex(index);
    connect(box,&QComboBox::currentIndexChanged,this,[this,key](int index) {
        if (index >= 0) store(key,index);
    });
}

void Preferences::bind(const QString &key, QSpinBox *spin)
{
    bool ok;
    const int number = value(key).toInt(&ok);
    if (ok && number >= spin->minimum() && number <= spin->maximum()) spin->setValue(number);
    connect(spin,&QSpinBox::valueChanged,this,[this,key](int number) { store(key,number); });
}

void Preferences::bind(const QString &key, QLineEdit *edit)
{
    const auto text = value(key);
    if (text.isValid()) edit->setText(text.toString());
    connect(edit,&QLineEdit::textChanged,this,[this,key](const QString &text) { store(key,text); });
}

void Preferences::bind(const QString &key, QAbstractButton *button)
{
    const auto checked = value(key);
    if (checked.isValid()) button->setChecked(checked.toBool());
    connect(button,&QAbstractButton::toggled,this,[this,key](bool on) { store(key,on); });
}

void Preferences::restoreWindow(QWidget *window)
{
    const auto geometry = value("window/geometry");
    if (geometry.isValid()) window->restoreGeometry(geometry.toByteArray());
    if (file.status() != QSettings::NoError) emit problem("无法读取配置 " + file.fileName());
}

void Preferences::saveWindow(QWidget *window)
{
    store("window/geometry",window->saveGeometry());
    flush();
}
