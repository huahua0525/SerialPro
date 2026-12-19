#include "window.h"
#include "monitor.h"
#include "theme.h"
#include <QtWidgets>
#include <QSerialPortInfo>

namespace {
class ChoiceDelegate : public QStyledItemDelegate {
public:
    explicit ChoiceDelegate(QComboBox *parent) : QStyledItemDelegate(parent), box(parent) {}

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto size = QStyledItemDelegate::sizeHint(option,index);
        return {size.width() + 36, qMax(32,size.height()+10)};
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const bool current = index.row() == box->currentIndex();
        const bool hovering = option.state.testFlag(QStyle::State_Selected);
        const auto row = option.rect.adjusted(3,1,-3,-1);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (current || hovering) {
            p->setPen(Qt::NoPen);
            p->setBrush(QColor(current ? "#23463e" : "#2b3545"));
            p->drawRoundedRect(row,5,5);
        }
        const QColor ink(current ? "#87efcc" : "#e2eaf6");
        p->setPen(ink);
        const auto label = row.adjusted(9,0,current ? -25 : -6,0);
        p->drawText(label,Qt::AlignVCenter | Qt::AlignLeft,
                    option.fontMetrics.elidedText(index.data().toString(),Qt::ElideRight,label.width()));
        if (current) {
            const auto origin = QPoint(row.right()-15,row.center().y());
            const QPoint tick[] = {origin+QPoint(-5,0),origin+QPoint(-2,3),origin+QPoint(5,-4)};
            p->setPen(QPen(ink,1.7,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p->drawPolyline(tick,3);
        }
        p->restore();
    }

private:
    QComboBox *box;
};

QComboBox *choices(const QStringList &items)
{
    auto box = new QComboBox;
    auto list = new QListView;
    list->setFrameShape(QFrame::NoFrame);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    box->setView(list);
    box->setItemDelegate(new ChoiceDelegate(box));
    auto popup = list->window();
    popup->setObjectName("choicePopup");
    popup->setStyleSheet("QFrame#choicePopup { background:#1b222d; border:none; }");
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

QFormLayout *section(QVBoxLayout *layout, Theme::Symbol symbol, QString title)
{
    if (layout->count()) {
        auto rule = new QWidget;
        rule->setObjectName("divider");
        rule->setFixedHeight(1);
        layout->addSpacing(4);
        layout->addWidget(rule);
        layout->addSpacing(4);
    }
    auto row = new QHBoxLayout;
    auto icon = new QLabel;
    icon->setPixmap(Theme::icon(symbol).pixmap(18,18));
    row->addWidget(icon);
    auto heading = new QLabel(title);
    heading->setObjectName("heading");
    row->addWidget(heading);
    row->addStretch();
    layout->addLayout(row);
    auto form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setVerticalSpacing(8);
    form->setHorizontalSpacing(14);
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

void Window::PortFields::bindSettings(Preferences &preferences, const QString &group)
{
    preferredName = preferences.value(group + "/name").toString();
    preferredSerial = preferences.value(group + "/serial").toString();
    name->setObjectName(group + "Device");
    baud->setObjectName(group + "Baud");
    connect(name,&QComboBox::currentIndexChanged,&preferences,[this,&preferences,group](int index) {
        if (index < 0) return;
        preferredName = name->itemText(index);
        preferredSerial = name->itemData(index).toString();
        preferences.store(group + "/name",preferredName);
        preferences.store(group + "/serial",preferredSerial);
    });
    preferences.bind(group + "/baud",baud);
    preferences.bind(group + "/bits",bits);
    preferences.bind(group + "/parity",parity);
    preferences.bind(group + "/stop",stop);
    preferences.bind(group + "/flow",flow);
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

Window::Window(const QString &dataDirectory)
    : preferences(QDir(dataDirectory).filePath("settings.ini")),
      directory(QDir(dataDirectory).filePath("logs"))
{
#ifdef Q_OS_WIN
    setFont(QFont("Microsoft YaHei UI"));
#endif
    setWindowTitle("SerialPro  ·  串口工作台");
    resize(1216,812);
    setMinimumSize(1020,630);
    setObjectName("workspace");
    setWindowIcon(Theme::icon(Theme::Pulse));
    setStyleSheet(Theme::stylesheet());
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(0,0,0,0);
    root->setSpacing(0);
    auto bar = new QWidget;
    bar->setObjectName("header");
    auto header = new QHBoxLayout(bar);
    header->setContentsMargins(23,14,22,14);
    header->setSpacing(12);
    root->addWidget(bar);
    auto logo = new QLabel;
    logo->setPixmap(Theme::icon(Theme::Pulse).pixmap(32,32));
    header->addWidget(logo);
    auto brand = new QLabel("SerialPro");
    brand->setObjectName("brand");
    header->addWidget(brand);
    auto divider = new QWidget;
    divider->setObjectName("divider");
    divider->setFixedSize(1,22);
    header->addSpacing(8);
    header->addWidget(divider);
    header->addSpacing(8);
    state = new QLabel("●   未连接");
    state->setObjectName("state");
    target = new QLabel("转发未启用");
    target->setObjectName("muted");
    header->addWidget(state);
    header->addWidget(target);
    header->addStretch();
    logState = new QLabel;
    logState->setObjectName("muted");
    header->addWidget(logState);
    auto folder = new QPushButton("记录目录");
    folder->setIcon(Theme::icon(Theme::Folder,"#abbcd1"));
    header->addWidget(folder);
    connectButton = new QPushButton("打开串口");
    connectButton->setObjectName("action");
    connectButton->setIcon(Theme::icon(Theme::Power,"#0c3429"));
    header->addWidget(connectButton);
    connect(connectButton,&QPushButton::clicked,this,&Window::toggle);
    connect(folder,&QPushButton::clicked,this,[this] {
        if (!QDir().mkpath(directory) || !QDesktopServices::openUrl(QUrl::fromLocalFile(directory)))
            showError("无法打开 " + directory);
    });
    auto body = new QHBoxLayout;
    body->setContentsMargins(18,18,18,18);
    body->setSpacing(16);
    root->addLayout(body,1);
    auto side = new QWidget;
    side->setObjectName("side");
    side->setFixedWidth(312);
    auto sidebar = new QVBoxLayout(side);
    sidebar->setContentsMargins(1,8,1,8);
    body->addWidget(side);
    auto scroll = new QScrollArea;
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setWidgetResizable(true);
    sidebar->addWidget(scroll);
    auto panel = new QWidget;
    panel->setObjectName("panel");
    scroll->setWidget(panel);
    panel->setAutoFillBackground(false);
    auto left = new QVBoxLayout(panel);
    left->setContentsMargins(17,10,17,12);
    left->setSpacing(9);
    settings = new QWidget;
    auto config = new QVBoxLayout(settings);
    config->setSpacing(10);
    config->setContentsMargins(0,0,0,0);
    left->addWidget(settings);
    auto serialSettings = section(config,Theme::Port,"串口设置");
    primary.setup(serialSettings);
    logFormat = choices({"JSONL","TXT","BIN"});
    logFormat->setObjectName("logFormat");
    logFormat->setToolTip("JSONL 结构化记录 · TXT 可读文本 · BIN 按方向保存原始字节");
    serialSettings->addRow("日志格式",logFormat);
    auto route = section(config,Theme::Route,"双向转发");
    // The UI names the peer. Persisted indices describe the local Route::Mode.
    mode = choices({"关闭","串口 ↔ 串口","串口 ↔ TCP 客户端","串口 ↔ TCP 服务端","串口 ↔ UDP"});
    mode->setItemData(Route::Server,"本机监听端口，等待 TCP 客户端接入",Qt::ToolTipRole);
    mode->setItemData(Route::Client,"本机主动连接目标 TCP 服务端",Qt::ToolTipRole);
    route->addRow("转发对端",mode);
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
        mode->setToolTip(mode->itemData(m,Qt::ToolTipRole).toString());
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
    connect(logging,&QCheckBox::toggled,logFormat,&QComboBox::setEnabled);
    auto options = new QHBoxLayout;
    options->addWidget(automatic);
    options->addStretch();
    options->addWidget(logging);
    config->insertLayout(2,options);
    auto framing = section(left,Theme::Frame,"接收分包");
    frame = choices({"即时读取","空闲超时","固定长度","分隔符","包头包尾"});
    timeout = number(0,60000,20);
    timeout->setSuffix(" ms");
    timeout->setSpecialValueText("禁用超时");
    size = number(1,1048576,64);
    delimiter = new QLineEdit("0D 0A");
    framing->addRow("方式",frame);
    framing->addRow("长度 (B)",size);
    framing->addRow("分隔 HEX",delimiter);
    prefix = new QLineEdit("AA 55");
    suffix = new QLineEdit("0D 0A");
    prefix->setObjectName("prefix");
    suffix->setObjectName("suffix");
    prefix->setMaxLength(192);
    suffix->setMaxLength(192);
    framing->addRow("包头 HEX",prefix);
    framing->addRow("包尾 HEX",suffix);
    framing->addRow("空闲时间",timeout);
    auto apply = new QPushButton("应用分包设置");
    apply->setObjectName("apply");
    framing->addRow(apply);
    auto fields = [this,framing](int index) {
        framing->setRowVisible(size,index == Framer::Length);
        framing->setRowVisible(delimiter,index == Framer::Delimiter);
        framing->setRowVisible(prefix,index == Framer::Markers);
        framing->setRowVisible(suffix,index == Framer::Markers);
        framing->setRowVisible(timeout,index != Framer::Immediate);
        timeout->setMinimum(index == Framer::Idle ? 1 : 0);
        timeout->setSpecialValueText(index == Framer::Idle ? "" : "禁用超时");
    };
    for (auto form : panel->findChildren<QFormLayout *>()) {
        for (int row=0; row<form->rowCount(); ++row) {
            if (auto label = form->itemAt(row,QFormLayout::LabelRole))
                label->widget()->setProperty("fieldLabel",true);
        }
    }
    fields(0);
    connect(frame,&QComboBox::currentIndexChanged,this,fields);
    connect(frame,&QComboBox::activated,this,[scroll,apply] {
        QTimer::singleShot(0,scroll,[scroll,apply] { scroll->ensureWidgetVisible(apply,0,12); });
    });
    connect(apply,&QPushButton::clicked,this,&Window::applyFrame);
    left->addStretch();
    auto right = new QVBoxLayout;
    right->setSpacing(12);
    body->addLayout(right,1);
    monitor = new Monitor;
    monitor->setObjectName("monitor");
    right->addWidget(monitor,1);
    notice = new QLabel;
    notice->setTextFormat(Qt::PlainText);
    notice->setObjectName("notice");
    notice->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    notice->hide();
    right->addWidget(notice);
    auto composer = new QWidget;
    composer->setObjectName("composer");
    right->addWidget(composer);
    auto editor = new QVBoxLayout(composer);
    editor->setContentsMargins(16,10,16,12);
    auto input = new QPlainTextEdit;
    input->setPlaceholderText("输入要发送到主串口的数据…");
    input->setFixedHeight(60);
    editor->addWidget(input);
    auto bottom = new QHBoxLayout;
    editor->addLayout(bottom);
    auto asHex = new QCheckBox("HEX 发送");
    bottom->addWidget(asHex);
    bottom->addStretch();
    auto shortcut = new QLabel("Ctrl + Enter");
    shortcut->setObjectName("muted");
    bottom->addWidget(shortcut);
    bottom->addSpacing(8);
    sendButton = new QPushButton("发送");
    sendButton->setIcon(Theme::icon(Theme::Send,"#0c3429"));
    sendButton->setObjectName("action");
    sendButton->setEnabled(false);
    sendButton->setShortcut(QKeySequence("Ctrl+Return"));
    bottom->addWidget(sendButton);
    // Construct every serial port, socket and timer on its permanent owner thread.
    auto context = new QObject;
    context->moveToThread(&ioThread);
    connect(&ioThread,&QThread::finished,context,&QObject::deleteLater);
    ioThread.setObjectName("serialIo");
    ioThread.start();
    QMetaObject::invokeMethod(context,[this,context] {
        bridge = new Bridge;
        bridge->setParent(context);
    },Qt::BlockingQueuedConnection);
    connect(sendButton,&QPushButton::clicked,this,[this,input,asHex] {
        auto data = input->toPlainText();
        auto bytes = asHex->isChecked() ? parseHex(data) : data.toUtf8();
        if (bytes.isEmpty()) return showError("请输入有效数据，HEX 需要成对的十六进制数字");
        QMetaObject::invokeMethod(bridge,[io=bridge,bytes] { io->send(bytes); });
    });
    connect(bridge,&Bridge::traffic,this,[this](const QString &dir,const QByteArray &bytes,const QString &endpoint) {
        auto now = QDateTime::currentDateTime();
        if (recording) journal.append(now,dir,bytes,endpoint);
        monitor->add(now,dir,bytes,endpoint);
    },Qt::DirectConnection);
    connect(bridge,&Bridge::problem,this,&Window::showError);
    connect(bridge,&Bridge::status,this,[this](QString a,QString b,bool online) {
        if (!active) return;
        state->setText("●  " + a);
        QString style = online ? "color:#70e2bd;background:#1e4038" : "color:#a9b7c8";
        if (state->styleSheet() != style) state->setStyleSheet(style);
        target->setText("转发  /  " + b);
        sendButton->setEnabled(online);
    });
    connect(&preferences,&Preferences::problem,this,&Window::showError);
    primary.bindSettings(preferences,"primary");
    secondary.bindSettings(preferences,"secondary");
    preferences.bind("serial/reconnect",automatic);
    preferences.bind("logging/enabled",logging);
    preferences.bind("logging/format",logFormat);
    preferences.bind("route/mode",mode);
    preferences.bind("route/bind",bind);
    preferences.bind("route/local",local);
    preferences.bind("route/host",host);
    preferences.bind("route/remote",remote);
    preferences.bind("framing/mode",frame);
    preferences.bind("framing/size",size);
    preferences.bind("framing/delimiter",delimiter);
    preferences.bind("framing/prefix",prefix);
    preferences.bind("framing/suffix",suffix);
    preferences.bind("framing/timeout",timeout);
    preferences.bind("send/hex",asHex);
    monitor->bindSettings(preferences);
    preferences.restoreWindow(this);

    connect(qApp,&QCoreApplication::aboutToQuit,this,&Window::stopSession);
    auto poll = new QTimer(this);
    connect(poll,&QTimer::timeout,this,[this] {
        if (!active && !closing && !scanning) {
            scanning = true;
            QMetaObject::invokeMethod(bridge,[this] {
                auto ports = QSerialPortInfo::availablePorts();
                QMetaObject::invokeMethod(this,[this,ports] {
                    scanning = false;
                    if (!active && !closing) updatePorts(ports);
                },Qt::QueuedConnection);
            });
        }
        maintainLogs();
        checkJournal();
    });
    maintainLogs();
    poll->start(1200);
    updatePorts(QSerialPortInfo::availablePorts());
}

void Window::closeEvent(QCloseEvent *event)
{
    if (active || closing) {
        exitRequested = true;
        event->ignore();
        stopSession();
        return;
    }
    preferences.saveWindow(this);
    QWidget::closeEvent(event);
}

Window::~Window()
{
    stopSession();
    // Shutdown without closeEvent (e.g. application quit) still releases both handles.
    if (closing) QMetaObject::invokeMethod(bridge,[] {},Qt::BlockingQueuedConnection);
    ioThread.quit();
    ioThread.wait();
    journal.close();
    preferences.flush();
}

void Window::updatePorts(const QList<QSerialPortInfo> &available)
{
    for (auto port : {&primary,&secondary}) {
        auto box = port->name;
        if (box->view()->isVisible()) continue;
        // Enumeration can change the combo index temporarily. Never persist that change.
        QSignalBlocker blocker(box);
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
        if (!port->preferredName.isEmpty()) {
            int index = box->findText(port->preferredName);
            if (index >= 0 && !port->preferredSerial.isEmpty() &&
                box->itemData(index).toString() != port->preferredSerial) index = -1;
            box->setPlaceholderText(port->preferredName + " · 未连接");
            box->setCurrentIndex(index);
        } else if (box->count() > 0) {
            box->setCurrentIndex(-1);
            blocker.unblock();
            box->setCurrentIndex(port == &secondary && box->count() > 1 ? 1 : 0);
        }
    }
}

void Window::showError(const QString &message)
{
    notice->setVisible(!message.isEmpty());
    notice->setText(message);
    notice->setToolTip(message);
}

void Window::maintainLogs()
{
    if (cleanup.valid()) {
        if (cleanup.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        auto error = cleanup.get();
        if (!error.isEmpty()) showError(error);
    }
    const auto now = QDateTime::currentDateTime();
    if (lastCleanup.date() == now.date() && lastCleanup.time().hour() == now.time().hour()) return;
    lastCleanup = now;
    cleanup = std::async(std::launch::async,Journal::removeExpired,directory,now);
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
    auto method = Framer::Mode(frame->currentIndex());
    auto head = parseHex(prefix->text());
    if (method == Framer::Markers) {
        sep = parseHex(suffix->text());
        if (head.isEmpty() || sep.isEmpty()) {
            showError("包头和包尾都需要填写成对的 HEX 字节");
            return false;
        }
    }
    QMetaObject::invokeMethod(bridge,[io=bridge,method,ms=timeout->value(),length=size->value(),sep,head] {
        io->framer.configure(method,ms,length,sep,head);
    });
    showError("分包已应用 · " + frame->currentText());
    return true;
}

void Window::stopSession()
{
    if (!active) return;
    active = false;
    closing = true;
    sendButton->setEnabled(false);
    connectButton->setEnabled(false);
    connectButton->setText("正在关闭…");
    state->setText("●  正在关闭");
    state->setStyleSheet("color:#a9b7c8");
    QMetaObject::invokeMethod(bridge,[this] {
        bridge->stop();
        journal.requestClose();
        QMetaObject::invokeMethod(this,[this] {
            closing = false;
            state->setText("●  未连接");
            target->setText("转发  /  未启用");
            settings->setEnabled(true);
            connectButton->setText("打开串口");
            if (recording) logState->setText("正在保存日志");
            finishJournal();
            if (exitRequested) close();
        },Qt::QueuedConnection);
    });
}

void Window::finishJournal()
{
    if (!journal.finished()) {
        QTimer::singleShot(20,this,&Window::finishJournal);
        return;
    }
    journal.close();
    checkJournal();
    if (recording) logState->setText("已保存");
    recording = false;
    connectButton->setEnabled(true);
}

void Window::toggle()
{
    showError({});
    if (active) {
        stopSession();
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
    showError({});
    logState->clear();
    if (logging->isChecked()) {
        if (!journal.open(directory,port.name,QDateTime::currentDateTime(),Journal::Format(logFormat->currentIndex())))
            return showError("无法创建日志文件 " + journal.error());
        logState->setText("●  " + logFormat->currentText() + " 记录中");
        logState->setToolTip(directory + " · 每小时分目录，滚动保留一个月");
        recording = true;
    }
    monitor->reset();
    settings->setEnabled(false);
    connectButton->setText("关闭会话");
    active = true;
    state->setText("●  连接中");
    QMetaObject::invokeMethod(bridge,[io=bridge,port,r,retry=automatic->isChecked()] {
        io->start(port,r,retry);
    });
}
