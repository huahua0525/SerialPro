#include "window.h"
#include "monitor.h"
#include <QtWidgets>
#include <QSerialPortInfo>

namespace {
QComboBox *choices(const QStringList &items)
{
    auto box = new QComboBox;
    box->addItems(items);
    box->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    return box;
}

QSpinBox *number(int min, int max, int value)
{
    auto box = new QSpinBox;
    box->setRange(min,max);
    box->setValue(value);
    box->setButtonSymbols(QAbstractSpinBox::NoButtons);
    return box;
}

QFormLayout *section(QVBoxLayout *layout, QString title)
{
    auto heading = new QLabel(title);
    heading->setObjectName("heading");
    layout->addWidget(heading);
    auto form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setVerticalSpacing(7);
    layout->addLayout(form);
    return form;
}

QByteArray parseHex(QString text)
{
    text.remove(QRegularExpression("\\s"));
    if (text.size()%2 || text.contains(QRegularExpression("[^0-9a-fA-F]"))) return {};
    return QByteArray::fromHex(text.toLatin1());
}
}

void Window::PortFields::setup(QFormLayout *form)
{
    name = choices({});
    name->setPlaceholderText("未发现串口");
    baud = number(1,12000000,115200);
    bits = choices({"8","7","6","5"});
    parity = choices({"无校验","偶校验","奇校验"});
    stop = choices({"1","2"});
    flow = choices({"无流控","RTS/CTS","XON/XOFF"});
    form->addRow("设备",name);
    form->addRow("波特率",baud);
    auto format = new QHBoxLayout;
    format->setSpacing(6);
    format->addWidget(bits,1);
    format->addWidget(parity,2);
    form->addRow("数据 / 校验",format);
    auto control = new QHBoxLayout;
    control->setSpacing(6);
    control->addWidget(stop,1);
    control->addWidget(flow,2);
    form->addRow("停止 / 流控",control);
}

Port Window::PortFields::read() const
{
    Port p;
    p.name = name->currentText();
    p.serial = name->currentData().toString();
    p.baud = baud->value();
    p.bits = QSerialPort::DataBits(bits->currentText().toInt());
    p.parity = parity->currentIndex() == 0 ? QSerialPort::NoParity :
               parity->currentIndex() == 1 ? QSerialPort::EvenParity : QSerialPort::OddParity;
    p.stop = stop->currentIndex() ? QSerialPort::TwoStop : QSerialPort::OneStop;
    p.flow = QSerialPort::FlowControl(flow->currentIndex());
    return p;
}

Window::Window()
{
#ifdef Q_OS_WIN
    setFont(QFont("Microsoft YaHei UI"));
#endif
    setWindowTitle("SerialPro  ·  串口工作台");
    resize(1170,810);
    setMinimumSize(980,640);
    setStyleSheet(R"(
        QWidget { background:#f2f5fa; color:#233552; font-size:14px; }
        #panel, #panel QWidget { background:white; }
        #panel, QScrollArea { border:none; border-radius:12px; }
        QLabel#brand { font-size:24px; font-weight:800; color:#1952c9; }
        QLabel#heading { font-size:15px; font-weight:bold; color:#2157bb; padding:5px 0; }
        QLabel#stats { color:#47617e; font-weight:bold; }
        QLabel#notice { color:#b34527; }
        QComboBox, QSpinBox, QLineEdit, QPlainTextEdit {
            padding:6px; border:1px solid #d1dbe9; border-radius:6px; background:white;
            selection-background-color:#386ed3; selection-color:white;
        }
        QComboBox:disabled, QSpinBox:disabled, QLineEdit:disabled { color:#728299; }
        QPushButton, #panel QPushButton { padding:8px 14px; border:none; background:#e1e9f7;
            color:#214885; border-radius:7px; font-weight:bold; }
        QPushButton:hover, #panel QPushButton:hover { background:#cfdff9; }
        QPushButton#action { background:#235ee0; color:white; padding:11px 22px; }
        QPushButton#action:hover { background:#194dc2; }
        QPushButton#action:disabled { background:#aebed7; }
        QPlainTextEdit#console { background:#101c30; color:#d4e4fb; padding:14px;
            border:none; border-radius:12px; font-size:15px; }
        QCheckBox { spacing:5px; }
    )");
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(22,16,22,18);
    root->setSpacing(13);
    auto header = new QHBoxLayout;
    root->addLayout(header);
    auto brand = new QLabel("SerialPro");
    brand->setObjectName("brand");
    header->addWidget(brand);
    header->addSpacing(20);
    state = new QLabel("●  未连接");
    target = new QLabel("转发  /  未启用");
    header->addWidget(state);
    header->addSpacing(18);
    header->addWidget(target);
    header->addStretch();
    directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/logs";
    logState = new QLabel;
    header->addWidget(logState);
    auto folder = new QPushButton("记录目录");
    header->addWidget(folder);
    connect(folder,&QPushButton::clicked,this,[this] {
        if (!QDir().mkpath(directory) || !QDesktopServices::openUrl(QUrl::fromLocalFile(directory)))
            showError("无法打开 " + directory);
    });
    auto body = new QHBoxLayout;
    body->setSpacing(18);
    root->addLayout(body,1);
    auto sidebar = new QVBoxLayout;
    body->addLayout(sidebar);
    auto scroll = new QScrollArea;
    scroll->setFixedWidth(330);
    scroll->setWidgetResizable(true);
    sidebar->addWidget(scroll);
    auto panel = new QWidget;
    panel->setObjectName("panel");
    scroll->setWidget(panel);
    auto left = new QVBoxLayout(panel);
    left->setContentsMargins(16,12,16,16);
    settings = new QWidget;
    auto config = new QVBoxLayout(settings);
    config->setContentsMargins(0,0,0,0);
    left->addWidget(settings);
    primary.setup(section(config,"01    主串口"));
    auto route = section(config,"02    双向转发");
    mode = choices({"关闭","串口 ↔ 串口","串口 ↔ TCP 服务端","串口 ↔ TCP 客户端","串口 ↔ UDP"});
    route->addRow("模式",mode);
    auto other = new QWidget;
    auto serial = new QFormLayout(other);
    serial->setContentsMargins(0,0,0,0);
    secondary.setup(serial);
    route->addRow(other);
    bind = new QLineEdit("127.0.0.1");
    local = number(1,65535,9000);
    host = new QLineEdit("127.0.0.1");
    remote = number(1,65535,9001);
    route->addRow("绑定 IP",bind);
    route->addRow("本地端口",local);
    route->addRow("目标地址",host);
    route->addRow("目标端口",remote);
    auto update = [this,route,other](int m) {
        route->setRowVisible(other,m == Route::Serial);
        for (QWidget *w : QList<QWidget*>{bind,local})
            route->setRowVisible(w,m == Route::Server || m == Route::Udp);
        for (QWidget *w : QList<QWidget*>{host,remote})
            route->setRowVisible(w,m == Route::Client || m == Route::Udp);
    };
    connect(mode,&QComboBox::currentIndexChanged,this,update);
    update(0);
    automatic = new QCheckBox("自动重连");
    logging = new QCheckBox("保存记录");
    logging->setToolTip(directory);
    automatic->setChecked(true);
    logging->setChecked(true);
    route->addRow(automatic,logging);
    auto framing = section(left,"03    接收分包");
    frame = choices({"即时读取","空闲超时","固定长度","分隔符"});
    timeout = number(0,60000,20);
    timeout->setSuffix(" ms");
    timeout->setSpecialValueText("禁用超时");
    size = number(1,1048576,64);
    delimiter = new QLineEdit("0D 0A");
    framing->addRow("方式",frame);
    framing->addRow("长度 (B)",size);
    framing->addRow("分隔 HEX",delimiter);
    framing->addRow("空闲时间",timeout);
    auto apply = new QPushButton("应用分包设置");
    framing->addRow(apply);
    auto fields = [this,framing](int index) {
        framing->setRowVisible(size,index == Framer::Length);
        framing->setRowVisible(delimiter,index == Framer::Delimiter);
        framing->setRowVisible(timeout,index != Framer::Immediate);
        timeout->setMinimum(index == Framer::Idle ? 1 : 0);
        timeout->setSpecialValueText(index == Framer::Idle ? "" : "禁用超时");
    };
    fields(0);
    connect(frame,&QComboBox::currentIndexChanged,this,fields);
    connect(apply,&QPushButton::clicked,this,&Window::applyFrame);
    left->addStretch();
    connectButton = new QPushButton("打开串口");
    connectButton->setObjectName("action");
    sidebar->addWidget(connectButton);
    connect(connectButton,&QPushButton::clicked,this,&Window::toggle);

    auto right = new QVBoxLayout;
    body->addLayout(right,1);
    monitor = new Monitor;
    monitor->setObjectName("monitor");
    right->addWidget(monitor,1);
    notice = new QLabel;
    notice->setTextFormat(Qt::PlainText);
    notice->setObjectName("notice");
    notice->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    right->addWidget(notice);
    auto input = new QPlainTextEdit;
    input->setPlaceholderText("输入待发送数据，按 Ctrl + Enter 发送到主串口");
    input->setFixedHeight(88);
    right->addWidget(input);
    auto bottom = new QHBoxLayout;
    right->addLayout(bottom);
    auto asHex = new QCheckBox("HEX 发送");
    bottom->addWidget(asHex);
    bottom->addStretch();
    sendButton = new QPushButton("发送数据");
    sendButton->setObjectName("action");
    sendButton->setEnabled(false);
    sendButton->setShortcut(QKeySequence("Ctrl+Return"));
    bottom->addWidget(sendButton);
    connect(sendButton,&QPushButton::clicked,this,[this,input,asHex] {
        auto data = input->toPlainText();
        auto bytes = asHex->isChecked() ? parseHex(data) : data.toUtf8();
        if (bytes.isEmpty()) return showError("请输入有效数据，HEX 需要成对的十六进制数字");
        bridge.send(bytes);
    });
    connect(&bridge,&Bridge::traffic,this,[this](const QString &dir,const QByteArray &bytes) {
        auto now = QDateTime::currentDateTime();
        if (recording && !journal.append(now,dir,bytes)) checkJournal();
        monitor->add(now,dir,bytes);
    });
    connect(&bridge,&Bridge::problem,this,&Window::showError);
    connect(&bridge,&Bridge::status,this,[this](QString a,QString b) {
        state->setText("●  " + a);
        QString style = bridge.online() ? "color:#00866a;font-weight:bold" : "color:#607390";
        if (state->styleSheet() != style) state->setStyleSheet(style);
        target->setText("转发  /  " + b);
        sendButton->setEnabled(bridge.online());
    });
    auto poll = new QTimer(this);
    connect(poll,&QTimer::timeout,this,[this] {
        if (!active) scan();
        checkJournal();
    });
    poll->start(1200);
    scan();
}

Window::~Window()
{
    bridge.stop();
    journal.close();
}

void Window::scan()
{
    const auto available = QSerialPortInfo::availablePorts();
    for (auto box : {primary.name,secondary.name}) {
        if (box->view()->isVisible()) continue;
        auto selected = box->currentText();
        auto old = box->currentData();
        for (int i=box->count()-1; i>=0; --i) {
            if (std::none_of(available.begin(),available.end(),[&](const auto &info) {
                return info.portName() == box->itemText(i) && info.serialNumber() == box->itemData(i);
            })) box->removeItem(i);
        }
        for (const auto &info : available) {
            if (box->findText(info.portName()) >= 0) continue;
            box->addItem(info.portName(),info.serialNumber());
            box->setItemData(box->count()-1,info.description(),Qt::ToolTipRole);
        }
        int index = box->findText(selected);
        if (!selected.isEmpty() && (index < 0 || box->itemData(index) != old))
            box->setCurrentIndex(-1);
        else if (selected.isEmpty() && box->count() > 0)
            box->setCurrentIndex(box == secondary.name && box->count() > 1 ? 1 : 0);
    }
}

void Window::showError(const QString &message)
{
    notice->setText(message);
    notice->setToolTip(message);
}

void Window::checkJournal()
{
    if (recording && !journal.error().isEmpty()) {
        recording = false;
        logState->setText("记录失败");
        showError(journal.error());
    }
}

bool Window::applyFrame()
{
    auto sep = parseHex(delimiter->text());
    if (frame->currentIndex() == Framer::Delimiter && sep.isEmpty()) {
        showError("请输入有效的 HEX 分隔符");
        return false;
    }
    bridge.framer.configure(Framer::Mode(frame->currentIndex()),timeout->value(),size->value(),sep);
    showError("分包已应用 · " + frame->currentText());
    return true;
}

void Window::toggle()
{
    notice->clear();
    if (active) {
        bridge.stop();
        journal.close();
        checkJournal();
        if (recording) logState->setText("已保存");
        active = recording = false;
        settings->setEnabled(true);
        connectButton->setText("打开串口");
        scan();
        return;
    }
    auto port = primary.read();
    if (port.name.isEmpty()) return showError("请选择主串口");
    Route r;
    r.mode = Route::Mode(mode->currentIndex());
    r.host = host->text().trimmed();
    r.bind = QHostAddress(bind->text().trimmed());
    r.local = local->value();
    r.remote = remote->value();
    r.port = secondary.read();
    if (r.mode == Route::Serial && (r.port.name.isEmpty() || r.port.name == port.name))
        return showError("请选择两个不同的串口");
    if ((r.mode == Route::Server || r.mode == Route::Udp) && r.bind.isNull())
        return showError("绑定地址必须是 IP 地址");
    if (r.mode == Route::Client && r.host.isEmpty()) return showError("请输入目标地址");
    if (r.mode == Route::Udp && (QHostAddress(r.host).isNull() ||
        QHostAddress(r.host).protocol() != r.bind.protocol()))
        return showError("UDP 目标必须为与绑定地址同版本的 IP");
    if (!applyFrame()) return;
    notice->clear();
    logState->clear();
    if (logging->isChecked()) {
        QString file = directory + "/" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz") +
                       "-" + port.name + ".jsonl";
        if (!QDir().mkpath(directory) || !journal.open(file))
            return showError("无法创建日志文件 " + journal.error());
        logState->setText("●  记录中");
        logState->setToolTip(file);
        recording = true;
    }
    monitor->reset();
    settings->setEnabled(false);
    connectButton->setText("关闭会话");
    active = true;
    bridge.start(port,r,automatic->isChecked());
}
