#include "decodedialog.h"
#include "preferences.h"
#include <QBoxLayout>
#include <QComboBox>
#include <QCheckBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QStackedWidget>

DecodeSettings DecodeDialog::restore(const Preferences &prefs)
{
    DecodeSettings s;
    const int mode = prefs.value("decode/mode").toInt();
    if (mode >= DecodeSettings::Off && mode <= DecodeSettings::Protobuf)
        s.mode = DecodeSettings::Mode(mode);
    if (prefs.value("decode/direction").isValid()) s.direction = prefs.value("decode/direction").toString();
    s.prefix = prefs.value("decode/prefix").toInt();
    s.suffix = prefs.value("decode/suffix").toInt();
    s.rules = prefs.value("decode/rules").toString();
    s.path = prefs.value("decode/path").toString();
    s.message = prefs.value("decode/message").toString();
    s.delimited = prefs.value("decode/delimited").toBool();
    return s;
}

void DecodeDialog::save(Preferences &prefs, const DecodeSettings &s)
{
    prefs.store("decode/mode",int(s.mode));
    prefs.store("decode/direction",s.direction);
    prefs.store("decode/prefix",s.prefix);
    prefs.store("decode/suffix",s.suffix);
    prefs.store("decode/rules",s.rules);
    prefs.store("decode/path",s.path);
    prefs.store("decode/message",s.message);
    prefs.store("decode/delimited",s.delimited);
}

DecodeSettings DecodeDialog::settings() const
{
    return {DecodeSettings::Mode(mode->currentIndex()),direction->currentData().toString(),
            prefix->value(),suffix->value(),rules->toPlainText(),path->text(),message->currentText(),delimited->isChecked()};
}

void DecodeDialog::loadMessages(const QString &selected)
{
    auto config = settings();
    config.mode = DecodeSettings::Protobuf;
    config.message = selected;
    Decoder decoder(config);
    message->clear();
    message->addItems(decoder.messages());
    if (!selected.isEmpty()) message->setCurrentIndex(message->findText(selected));
    else if (message->count() > 1) message->setCurrentIndex(-1);
    notice->setText(message->currentIndex() < 0 ? decoder.error() : QString());
}

DecodeDialog::DecodeDialog(QWidget *parent, const DecodeSettings &s) : QDialog(parent)
{
    setWindowTitle("数据包解析");
    resize(660,590);
    setStyleSheet(R"(
        QDialog { background:#171b23; }
        QPlainTextEdit { background:#0d121a; border:1px solid #333b49; border-radius:7px; padding:8px; }
        QPlainTextEdit#preview { color:#81e6c4; }
    )");
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(22,18,22,18);
    layout->setSpacing(12);
    auto label = [](const QString &text,const char *style) {
        auto value = new QLabel(text);
        value->setObjectName(style);
        value->setTextFormat(Qt::PlainText);
        return value;
    };
    auto top = new QHBoxLayout;
    top->addWidget(label("解析方式","heading"));
    mode = new QComboBox;
    mode->setObjectName("decodeMode");
    mode->addItems({"关闭","自定义字段","Protobuf / nanopb"});
    top->addWidget(mode,1);
    top->addSpacing(12);
    top->addWidget(label("数据来源","heading"));
    direction = new QComboBox;
    direction->addItem("主串口接收 · RX","RX");
    direction->addItem("主串口发送 · TX","TX");
    direction->addItem("转发端接收 · IN","IN");
    direction->addItem("转发端发送 · OUT","OUT");
    direction->addItem("全部收发","*");
    direction->setCurrentIndex(direction->findData(s.direction));
    top->addWidget(direction,1);
    layout->addLayout(top);
    auto bytes = new QHBoxLayout;
    auto skip = [&](QString title,int count) {
        bytes->addWidget(label(title,"muted"));
        auto box = new QSpinBox;
        box->setRange(0,1048576);
        box->setSuffix(" B");
        box->setValue(count);
        bytes->addWidget(box,1);
        return box;
    };
    prefix = skip("跳过包头",s.prefix);
    bytes->addSpacing(12);
    suffix = skip("跳过包尾",s.suffix);
    layout->addLayout(bytes);
    auto pages = new QStackedWidget;
    auto off = label("选择解析方式后，悬停在报文的下划线区域可查看解析结果。\n原始数据、转发和日志保持不变。","muted");
    off->setAlignment(Qt::AlignCenter);
    pages->addWidget(off);
    auto fields = new QWidget;
    auto custom = new QVBoxLayout(fields);
    custom->setContentsMargins(0,0,0,0);
    custom->addWidget(label("字段名    偏移（从 0 起）    类型    长度（仅 hex / utf8）","heading"));
    rules = new QPlainTextEdit;
    rules->setObjectName("decodeRules");
    rules->setPlainText(s.rules);
    rules->setPlaceholderText("设备号 0 u8\n温度 1 i16le\n名称 3 utf8 4");
    custom->addWidget(rules);
    custom->addWidget(label("u8 / i8   ·   u16 / i16 / u32 / i32 / u64 / i64 / f32 / f64 后加 le 小端或 be 大端\n例  温度 1 i16le    从第 2 字节读取小端有符号整数。每行一个字段，# 后为注释。","muted"));
    pages->addWidget(fields);
    auto proto = new QWidget;
    auto form = new QFormLayout(proto);
    form->setContentsMargins(0,12,0,0);
    form->setVerticalSpacing(12);
    auto source = new QHBoxLayout;
    path = new QLineEdit(s.path);
    path->setReadOnly(true);
    path->setPlaceholderText("选择协议定义文件");
    source->addWidget(path);
    auto browse = new QPushButton("导入 .proto");
    source->addWidget(browse);
    form->addRow("协议文件",source);
    message = new QComboBox;
    message->setObjectName("rootMessage");
    if (!s.message.isEmpty()) message->addItem(s.message);
    message->setPlaceholderText("选择根消息类型");
    message->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    form->addRow("根消息",message);
    delimited = new QCheckBox("包含 Varint 长度前缀（pb_encode_delimited）");
    delimited->setChecked(s.delimited);
    form->addRow("消息格式",delimited);
    form->addRow(label("已内置 nanopb.proto，优先使用协议目录中的同名文件。每个分包对应一条消息。","muted"));
    pages->addWidget(proto);
    layout->addWidget(pages,1);
    notice = label({},"notice");
    notice->setWordWrap(true);
    layout->addWidget(notice);
    auto sample = new QHBoxLayout;
    auto hex = new QLineEdit;
    hex->setObjectName("sampleHex");
    hex->setPlaceholderText("输入完整报文 HEX，如 08 96 01");
    sample->addWidget(hex);
    auto preview = new QPushButton("试解析");
    preview->setObjectName("apply");
    sample->addWidget(preview);
    layout->addLayout(sample);
    result = new QPlainTextEdit;
    result->setObjectName("preview");
    result->setReadOnly(true);
    result->setPlaceholderText("试解析只在本地运行，不会发送数据");
    layout->addWidget(result,1);
    auto actions = new QHBoxLayout;
    auto license = new QPushButton("开源许可");
    license->setObjectName("tool");
    actions->addWidget(license);
    actions->addStretch();
    auto cancel = new QPushButton("取消");
    auto apply = new QPushButton("应用解析");
    apply->setObjectName("action");
    actions->addWidget(cancel);
    actions->addWidget(apply);
    layout->addLayout(actions);
    for (auto button : findChildren<QPushButton *>()) button->setAutoDefault(false);
    connect(license,&QPushButton::clicked,this,[this] {
        QFile file(":/protobuf/LICENSE");
        QFile nanopb(":/nanopb/LICENSE.txt");
        if (file.open(QIODevice::ReadOnly) && nanopb.open(QIODevice::ReadOnly)) {
            QMessageBox box(this);
            box.setWindowTitle("开源许可");
            box.setText("Protobuf 3.21.12   ·   nanopb 0.4.9.3");
            box.setDetailedText(QString::fromUtf8(file.readAll())+"\n\n"+QString::fromUtf8(nanopb.readAll()));
            box.exec();
        }
    });
    connect(browse,&QPushButton::clicked,this,[this] {
        auto file = QFileDialog::getOpenFileName(this,"导入 Protobuf 定义",path->text(),"Protobuf (*.proto)");
        if (file.isEmpty()) return;
        path->setText(file);
        loadMessages({});
    });
    connect(message,&QComboBox::currentIndexChanged,this,[this] { notice->clear(); });
    connect(mode,&QComboBox::currentIndexChanged,pages,&QStackedWidget::setCurrentIndex);
    auto update = [this,hex,preview](int index) {
        bool enabled = index != DecodeSettings::Off;
        for (auto w : QList<QWidget *>{direction,prefix,suffix,hex,preview}) w->setEnabled(enabled);
        notice->clear();
        result->clear();
        if (index == DecodeSettings::Protobuf && !path->text().isEmpty())
            loadMessages(message->currentText());
    };
    connect(mode,&QComboBox::currentIndexChanged,this,update);
    update(0);
    mode->setCurrentIndex(s.mode);
    connect(preview,&QPushButton::clicked,this,[this,hex] {
        auto input = hex->text().remove(QRegularExpression("\\s+"));
        if (input.isEmpty() || input.size()%2 || input.contains(QRegularExpression("[^0-9a-fA-F]")))
            return result->setPlainText("请输入成对的十六进制字节");
        result->setPlainText(Decoder(settings()).decode(QByteArray::fromHex(input.toLatin1())));
    });
    connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
    connect(apply,&QPushButton::clicked,this,[this] {
        const auto error = Decoder(settings()).error();
        if (!error.isEmpty()) return notice->setText(error);
        accept();
    });
}
