#include "clientwindow.h"
#include "chatclient.h"
#include "protocol.h"

#include <QApplication>
#include <QComboBox>
#include <QFont>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSpinBox>
#include <QSplitter>
#include <QStyle>
#include <QTextBrowser>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

ClientWindow::ClientWindow(QWidget *parent)
    : QWidget(parent)
{
    buildUi();
    applyStyle();

    // ---------------- 网络线程：moveToThread 方式 ----------------
    m_thread = new QThread(this);
    m_worker = new ChatClient();              // 此时属于主线程
    m_worker->moveToThread(m_thread);         // 交给工作线程，之后 socket 也在该线程创建

    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(this, &ClientWindow::requestConnect, m_worker, &ChatClient::openConnection);
    connect(this, &ClientWindow::requestClose, m_worker, &ChatClient::closeConnection);
    connect(this, &ClientWindow::requestSend, m_worker, &ChatClient::sendJson);

    connect(m_worker, &ChatClient::connected, this, &ClientWindow::onConnected);
    connect(m_worker, &ChatClient::disconnected, this, &ClientWindow::onDisconnected);
    connect(m_worker, &ChatClient::jsonReceived, this, &ClientWindow::onJsonReceived);

    m_thread->start();

    setUiConnected(false);
    appendNotice(QStringLiteral("请输入昵称并点击“连接”，加入聊天室"));
}

ClientWindow::~ClientWindow()
{
    if (m_thread) {
        m_thread->quit();
        m_thread->wait(1500);
    }
}

void ClientWindow::buildUi()
{
    setWindowTitle(QStringLiteral("聊天室客户端"));
    resize(880, 620);

    // 顶部：服务器 / 端口 / 昵称 / 连接
    m_hostEdit = new QLineEdit(QStringLiteral("127.0.0.1"), this);
    m_hostEdit->setFixedWidth(130);
    m_portBox = new QSpinBox(this);
    m_portBox->setRange(1024, 65535);
    m_portBox->setValue(chat::kDefaultPort);
    m_nickEdit = new QLineEdit(this);
    m_nickEdit->setMaxLength(chat::kMaxNickLength);
    m_nickEdit->setPlaceholderText(QStringLiteral("昵称，例如 Alice"));
    m_nickEdit->setFixedWidth(150);
    m_connectBtn = new QPushButton(QStringLiteral("连接"), this);
    m_connectBtn->setMinimumWidth(96);
    connect(m_connectBtn, &QPushButton::clicked, this, &ClientWindow::onConnectButtonClicked);
    connect(m_nickEdit, &QLineEdit::returnPressed, this, &ClientWindow::onConnectButtonClicked);

    auto *topLayout = new QHBoxLayout;
    topLayout->addWidget(new QLabel(QStringLiteral("服务器"), this));
    topLayout->addWidget(m_hostEdit);
    topLayout->addWidget(new QLabel(QStringLiteral("端口"), this));
    topLayout->addWidget(m_portBox);
    topLayout->addSpacing(10);
    topLayout->addWidget(new QLabel(QStringLiteral("昵称"), this));
    topLayout->addWidget(m_nickEdit);
    topLayout->addWidget(m_connectBtn);
    topLayout->addStretch();

    // 中间：聊天记录 + 在线用户
    m_chatView = new QTextBrowser(this);
    m_chatView->setOpenLinks(false);
    m_chatView->setFont(QFont(QStringLiteral("Microsoft YaHei"), 10));

    m_onlineLabel = new QLabel(this);
    auto *chatHeader = new QHBoxLayout;
    chatHeader->addWidget(new QLabel(QStringLiteral("聊天记录"), this));
    chatHeader->addStretch();
    chatHeader->addWidget(m_onlineLabel);

    auto *chatLayout = new QVBoxLayout;
    chatLayout->addLayout(chatHeader);
    chatLayout->addWidget(m_chatView, 1);
    auto *chatPanel = new QWidget(this);
    chatPanel->setLayout(chatLayout);

    m_userList = new QListWidget(this);
    connect(m_userList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        const QString name = item->data(Qt::UserRole).toString();
        if (!name.isEmpty())
            m_targetBox->setCurrentText(name);
    });

    auto *userLayout = new QVBoxLayout;
    userLayout->addWidget(new QLabel(QStringLiteral("在线用户"), this));
    userLayout->addWidget(m_userList, 1);
    auto *tip = new QLabel(QStringLiteral("双击某个用户即可切换成私聊"), this);
    tip->setWordWrap(true);
    tip->setStyleSheet(QStringLiteral("color:#8a8f99;"));
    userLayout->addWidget(tip);
    auto *userPanel = new QWidget(this);
    userPanel->setLayout(userLayout);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(chatPanel);
    splitter->addWidget(userPanel);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({660, 200});

    // 底部：私聊对象 + 输入框 + 发送
    m_targetBox = new QComboBox(this);
    m_targetBox->addItem(QStringLiteral("所有人"));
    m_targetBox->setMinimumWidth(110);

    m_inputEdit = new QLineEdit(this);
    m_inputEdit->setPlaceholderText(QStringLiteral("输入消息后回车发送（Ctrl+Enter 亦可）"));
    connect(m_inputEdit, &QLineEdit::returnPressed, this, &ClientWindow::sendCurrentInput);

    m_sendBtn = new QPushButton(QStringLiteral("发送"), this);
    m_sendBtn->setMinimumWidth(96);
    connect(m_sendBtn, &QPushButton::clicked, this, &ClientWindow::sendCurrentInput);

    auto *inputLayout = new QHBoxLayout;
    inputLayout->addWidget(new QLabel(QStringLiteral("发送给"), this));
    inputLayout->addWidget(m_targetBox);
    inputLayout->addWidget(m_inputEdit, 1);
    inputLayout->addWidget(m_sendBtn);

    // 状态栏
    m_statusLabel = new QLabel(this);
    auto *statusLayout = new QHBoxLayout;
    statusLayout->addWidget(m_statusLabel);
    statusLayout->addStretch();

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(topLayout);
    mainLayout->addWidget(splitter, 1);
    mainLayout->addLayout(inputLayout);
    mainLayout->addLayout(statusLayout);
}

void ClientWindow::applyStyle()
{
    setStyleSheet(QStringLiteral(
        "QWidget{background:#f6f7f9;color:#20242b;font-size:13px;}"
        "QTextBrowser,QListWidget{background:#ffffff;border:1px solid #dcdfe5;border-radius:8px;padding:4px;}"
        "QLineEdit,QSpinBox,QComboBox{background:#ffffff;border:1px solid #dcdfe5;border-radius:6px;"
        "padding:6px 8px;}"
        "QLineEdit:focus,QSpinBox:focus,QComboBox:focus{border:1px solid #3b82f6;}"
        "QPushButton{background:#3b82f6;color:#ffffff;border:none;border-radius:6px;padding:7px 16px;}"
        "QPushButton:hover{background:#2f74e0;}"
        "QPushButton:disabled{background:#c7ccd4;}"
        "QPushButton#disconnectButton{background:#ef4444;}"
        "QPushButton#disconnectButton:hover{background:#dc2626;}"));
}

void ClientWindow::setServerInfo(const QString &host, quint16 port, const QString &nick)
{
    m_hostEdit->setText(host);
    m_portBox->setValue(port);
    m_nickEdit->setText(nick);
    if (!nick.isEmpty())
        setWindowTitle(QStringLiteral("聊天室客户端 - %1").arg(nick));
}

void ClientWindow::connectNow()
{
    if (m_nickEdit->text().trimmed().isEmpty())
        m_nickEdit->setText(QStringLiteral("User%1").arg(QRandomGenerator::global()->bounded(100, 999)));
    onConnectButtonClicked();
}

void ClientWindow::autoSend(const QString &text, const QString &to)
{
    m_autoText = text;
    m_autoTo = to;
}

void ClientWindow::quitAfter(int ms)
{
    QTimer::singleShot(ms, qApp, &QCoreApplication::quit);
}

void ClientWindow::onConnectButtonClicked()
{
    if (m_loggedIn || m_connecting) {
        // 断开连接
        emit requestClose();
        m_connecting = false;
        setUiConnected(false);
        appendNotice(QStringLiteral("已主动断开连接"), QStringLiteral("#b45309"));
        return;
    }

    const QString nick = m_nickEdit->text().trimmed();
    if (nick.isEmpty()) {
        appendNotice(QStringLiteral("昵称不能为空"), QStringLiteral("#c0392b"));
        m_nickEdit->setFocus();
        return;
    }

    m_nick = nick;
    m_serverDesc = QStringLiteral("%1:%2").arg(m_hostEdit->text().trimmed()).arg(m_portBox->value());
    m_connecting = true;
    m_connectBtn->setEnabled(false);
    m_statusLabel->setText(QStringLiteral("● 正在连接 %1 ...").arg(m_serverDesc));
    m_statusLabel->setStyleSheet(QStringLiteral("color:#b45309;"));

    emit requestConnect(m_hostEdit->text().trimmed(), static_cast<quint16>(m_portBox->value()));
}

void ClientWindow::onConnected()
{
    m_connecting = true;
    m_statusLabel->setText(QStringLiteral("● 已连接，正在登录…"));
    m_statusLabel->setStyleSheet(QStringLiteral("color:#b45309;"));
    m_connectBtn->setEnabled(true);

    // 连上之后立刻发送 login 帧（由工作线程写入 socket）
    emit requestSend(chat::loginMessage(m_nick));
}

void ClientWindow::onDisconnected(const QString &reason)
{
    const bool wasLoggedIn = m_loggedIn;
    m_loggedIn = false;
    m_connecting = false;
    setUiConnected(false);

    m_statusLabel->setText(QStringLiteral("● 未连接 - %1").arg(reason));
    m_statusLabel->setStyleSheet(QStringLiteral("color:#c0392b;font-weight:600;"));
    appendNotice(reason, QStringLiteral("#c0392b"));
    if (wasLoggedIn)
        appendNotice(QStringLiteral("你已离开聊天室，可以修改服务器地址后重连"), QStringLiteral("#b45309"));

    // 自动重连（命令行 --auto-reconnect 打开，也可只用界面手动重连）
    if (m_autoReconnect && !m_nick.isEmpty()) {
        appendNotice(QStringLiteral("2 秒后自动重连…"), QStringLiteral("#b45309"));
        QTimer::singleShot(2000, this, [this] {
            if (!m_loggedIn && !m_connecting)
                onConnectButtonClicked();
        });
    }
}

void ClientWindow::onJsonReceived(const QJsonObject &obj)
{
    const QString msgType = obj.value(QStringLiteral("type")).toString();

    if (msgType == chat::type::LoginOk()) {
        m_nick = obj.value(QStringLiteral("name")).toString(m_nick);
        m_loggedIn = true;
        m_connecting = false;
        setWindowTitle(QStringLiteral("聊天室客户端 - %1").arg(m_nick));
        setUiConnected(true);
        m_statusLabel->setText(QStringLiteral("● 已连接 %1    昵称：%2").arg(m_serverDesc, m_nick));
        m_statusLabel->setStyleSheet(QStringLiteral("color:#15803d;font-weight:600;"));
        appendNotice(QStringLiteral("已加入聊天室，当前在线 %1 人")
                         .arg(obj.value(QStringLiteral("online")).toInt()));
        QStringList users;
        const QJsonArray arr = obj.value(QStringLiteral("users")).toArray();
        for (const QJsonValue &v : arr)
            users << v.toString();
        onUserListReceived(users);
        m_inputEdit->setFocus();

        if (!m_autoText.isEmpty() && !m_autoSent) {
            m_autoSent = true;
            QTimer::singleShot(900, this, &ClientWindow::sendAutoMessage);
        }
    } else if (msgType == chat::type::UserList()) {
        QStringList users;
        const QJsonArray arr = obj.value(QStringLiteral("users")).toArray();
        for (const QJsonValue &v : arr)
            users << v.toString();
        onUserListReceived(users);
        m_onlineLabel->setText(QStringLiteral("在线 %1 人").arg(users.size()));
    } else if (msgType == chat::type::Chat()) {
        displayChat(obj);
    } else if (msgType == chat::type::System()) {
        const bool closing = obj.value(QStringLiteral("closing")).toBool();
        appendNotice(obj.value(QStringLiteral("text")).toString(),
                     closing ? QStringLiteral("#c0392b") : QStringLiteral("#8a8f99"));
        if (closing) {
            m_statusLabel->setText(QStringLiteral("● 服务器已关闭"));
            m_statusLabel->setStyleSheet(QStringLiteral("color:#c0392b;font-weight:600;"));
        }
    } else if (msgType == chat::type::Error()) {
        appendNotice(QStringLiteral("服务器提示：%1").arg(obj.value(QStringLiteral("text")).toString()),
                     QStringLiteral("#c0392b"));
    }
}

void ClientWindow::onUserListReceived(const QStringList &users)
{
    if (users.isEmpty()) {
        // 登录成功时主动刷新一次（服务器随后还会推送 user_list）
        return;
    }

    const QString current = m_targetBox->currentText();
    m_userList->clear();
    m_targetBox->blockSignals(true);
    m_targetBox->clear();
    m_targetBox->addItem(QStringLiteral("所有人"));

    for (const QString &name : users) {
        auto *item = new QListWidgetItem(name == m_nick ? QStringLiteral("%1（我）").arg(name) : name,
                                         m_userList);
        item->setData(Qt::UserRole, name);
        if (name == m_nick) {
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
            item->setForeground(QColor(QStringLiteral("#15803d")));
        }
        m_targetBox->addItem(name);
    }
    m_targetBox->blockSignals(false);

    if (!current.isEmpty() && m_targetBox->findText(current) >= 0)
        m_targetBox->setCurrentText(current);
    else
        m_targetBox->setCurrentIndex(0);

    m_onlineLabel->setText(QStringLiteral("在线 %1 人").arg(users.size()));
}

void ClientWindow::displayChat(const QJsonObject &obj)
{
    const QString from = obj.value(QStringLiteral("from")).toString();
    const QString text = obj.value(QStringLiteral("text")).toString().toHtmlEscaped();
    const QString time = obj.value(QStringLiteral("time")).toString();
    const bool priv = obj.value(QStringLiteral("private")).toBool();

    QString head;
    if (priv) {
        const QString to = obj.value(QStringLiteral("to")).toString();
        const QString route = (from == m_nick) ? QStringLiteral("我 → %1").arg(to)
                                               : QStringLiteral("%1 → 我").arg(from.toHtmlEscaped());
        head = QStringLiteral("<span style='color:#7e22ce;font-weight:600;'>【私聊】%1</span>").arg(route);
    } else {
        head = QStringLiteral("<span style='color:#1d4ed8;font-weight:600;'>%1</span>")
                   .arg(from.toHtmlEscaped());
    }

    m_chatView->append(QStringLiteral("<div style='margin:3px 0;'>"
                                      "<span style='color:#9aa0a6;'>[%1]</span> %2：%3</div>")
                           .arg(time, head, text));
}

void ClientWindow::sendCurrentInput()
{
    if (!m_loggedIn) {
        appendNotice(QStringLiteral("尚未连接服务器，无法发送消息"), QStringLiteral("#c0392b"));
        return;
    }
    const QString text = m_inputEdit->text().trimmed();
    if (text.isEmpty())
        return;

    const QString target = m_targetBox->currentText();
    if (target.isEmpty() || target == QStringLiteral("所有人"))
        emit requestSend(chat::broadcastRequest(text));
    else
        emit requestSend(chat::privateRequest(target, text));

    m_inputEdit->clear();
    m_inputEdit->setFocus();
}

void ClientWindow::sendAutoMessage()
{
    if (!m_loggedIn)
        return;
    if (m_autoTo.isEmpty() || m_autoTo == QStringLiteral("所有人"))
        emit requestSend(chat::broadcastRequest(m_autoText));
    else
        emit requestSend(chat::privateRequest(m_autoTo, m_autoText));

    if (!m_autoTo.isEmpty() && m_autoTo != QStringLiteral("所有人"))
        m_targetBox->setCurrentText(m_autoTo);
}

void ClientWindow::appendNotice(const QString &text, const QString &color)
{
    m_chatView->append(QStringLiteral("<div style='color:%1;margin:3px 0;'>%2 %3</div>")
                           .arg(color, chat::nowTime(), text.toHtmlEscaped()));
}

void ClientWindow::setUiConnected(bool connected)
{
    m_nickEdit->setEnabled(!connected);
    m_hostEdit->setEnabled(!connected);
    m_portBox->setEnabled(!connected);
    m_inputEdit->setEnabled(connected);
    m_sendBtn->setEnabled(connected);
    m_targetBox->setEnabled(connected);
    m_connectBtn->setText(connected ? QStringLiteral("断开") : QStringLiteral("连接"));
    m_connectBtn->setObjectName(connected ? QStringLiteral("disconnectButton")
                                          : QStringLiteral("connectButton"));
    m_connectBtn->style()->unpolish(m_connectBtn);
    m_connectBtn->style()->polish(m_connectBtn);
    m_connectBtn->setEnabled(true);
}
