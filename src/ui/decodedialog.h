#pragma once
#include "parsing/decoder.h"
#include <QDialog>

class Preferences;
class QComboBox;
class QCheckBox;
class QSpinBox;
class QPlainTextEdit;
class ResultText;
class QLineEdit;
class QLabel;

class DecodeDialog : public QDialog {
public:
    DecodeDialog(QWidget *parent, const DecodeSettings &settings);
    DecodeSettings settings() const;
    static DecodeSettings restore(const Preferences &prefs);
    static void save(Preferences &prefs, const DecodeSettings &settings);
private:
    void loadMessages(const QString &selected);
    QComboBox *mode, *direction, *message;
    QSpinBox *prefix, *suffix;
    QLineEdit *path;
    QCheckBox *delimited;
    QPlainTextEdit *rules;
    ResultText *result;
    QLabel *notice;
};
