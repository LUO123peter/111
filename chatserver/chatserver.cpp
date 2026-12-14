#include "chatserver.h"
#include "protocol.h"

#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkInterface>
#include <QThread>
#include <QThreadPool>

ChatServer::ChatServer(QObject *parent)
    : QTcpServer(parent)
{
    m_pool = new QThreadPool(this);
    // 线程池大小：机器核数的 2 倍，至少 8 个，保证多客户端同时在线时不排队
    m_pool->setMaxThreadCount(qMax(8, QThread::idealThreadCount() * 2));
    m_pool->setExpiryTimeout(30000);
}

ChatServer::~ChatServer()
{
    stopServer();
    // 等工作线程全部退出，避免工作线程回调正在销毁的 ChatServer
    if (m_pool)
        m_pool->waitForDone(3000);
}

bool ChatServer::startServer(quint16 port)
{
    if (isListening())
        return true;

    if (!listen(QHostAddress::Any, port)) {
        emit logMessage(QStringLiteral("[错误] 监听端口 %1 失败：%2").arg(port).arg(errorString()));
        return false;
    }

    const auto addresses = QNetworkInterface::allAddresses();
    for (const QHostAddress &addr : addresses) {
        if (addr.protocol() == QAbstractSocket::IPv4Protocol && !addr.isLoopback())
            emit logMessage(QStringLiteral("[信息] 本机可用地址：%1:%2").arg(addr.toString()).arg(port));
    }
    emit logMessage(QStringLiteral("[状态] 服务器启动成功，监听 0.0.0.0:%1，线程池上限 %2 个线程")
                        .arg(port)
                        .arg(m_pool->maxThreadCount()));
    return true;
}

void ChatServer::stopServer()
{
    if (!isListening() && m_sessions.isEmpty()) {
        emit logMessage(QStringLiteral("[状态] 服务器当前未运行"));
        return;
    }

    if (isListening()) {
        close();   // 停止监听，新连接会被拒绝
        emit logMessage(QStringLiteral("[状态] 已停止监听，正在通知 %1 个客户端下线").arg(m_sessions.size()));
    }

    const auto ids = m_sessions.keys();
    for (quint64 id : ids) {
        SessionMailboxPtr box = m_sessions.value(id).mailbox;
        if (!box)
            continue;
        QJsonObject bye = chat::systemMessage(QStringLiteral("服务器已关闭，连接即将断开"));
        bye.insert(QStringLiteral("closing"), true);
        box->enqueue(bye);
        box->requestStop();
    }
    m_sessions.clear();
    emit userListChanged(userNames(), m_totalConnections);
}

QStringList ChatServer::onlineUsers() const
{
    return userNames();
}

QStringList ChatServer::userNames() const
{
    QStringList names;
    for (auto it = m_sessions.constBegin(); it != m_sessions.constEnd(); ++it) {
        if (!it.value().name.isEmpty())
            names << it.value().name;
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

void ChatServer::incomingConnection(qintptr socketDescriptor)
{
    const quint64 id = m_nextSessionId++;
    ++m_totalConnections;

    // 信箱在主线程创建，和后续的工作线程共享（QSharedPointer 引用计数，线程安全）
    SessionInfo info;
    info.mailbox = SessionMailboxPtr::create();
    info.name = QString();
    m_sessions.insert(id, info);

    emit logMessage(QStringLiteral("[连接] 新连接接入：会话#%1，socket 描述符=%2，累计连接=%3")
                        .arg(id)
                        .arg(socketDescriptor)
                        .arg(m_totalConnections));
    emit userListChanged(userNames(), m_totalConnections);

    m_pool->start(new SessionRunnable(id, socketDescriptor, info.mailbox, this));
}

void ChatServer::handleSessionClosed(quint64 id)
{
    auto it = m_sessions.find(id);
    if (it == m_sessions.end())
        return;

    const QString name = it->name;
    m_sessions.erase(it);

    if (name.isEmpty()) {
        emit logMessage(QStringLiteral("[断开] 会话#%1 在登录前断开（在线用户 %2 人）")
                            .arg(id)
                            .arg(onlineCount()));
    } else {
        emit logMessage(QStringLiteral("[断开] 用户 %1（会话#%2）已离开，在线用户 %3 人")
                            .arg(name)
                            .arg(id)
                            .arg(onlineCount()));
        broadcastSystem(QStringLiteral("%1 离开了聊天室").arg(name));
    }

    broadcastUserList();
    emit userListChanged(userNames(), m_totalConnections);
}

void ChatServer::handleLine(quint64 id, const QString &line)
{
    auto it = m_sessions.find(id);
    if (it == m_sessions.end())
        return;

    QJsonParseError err {};
    const QJsonDocument doc = QJsonDocument::fromJson(line.toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        emit logMessage(QStringLiteral("[异常] 会话#%1 收到非法 JSON：%2").arg(id).arg(err.errorString()));
        sendJson(id, chat::errorMessage(QStringLiteral("消息格式错误，不是合法的 JSON")));
        return;
    }

    const QJsonObject obj = doc.object();
    const QString msgType = obj.value(QStringLiteral("type")).toString();

    if (msgType == chat::type::Login()) {
        handleLogin(id, *it, obj);
    } else if (msgType == chat::type::Chat()) {
        handleBroadcast(id, *it, obj);
    } else if (msgType == chat::type::Private()) {
        handlePrivate(id, *it, obj);
    } else if (msgType == chat::type::Logout()) {
        if (!it->name.isEmpty())
            emit logMessage(QStringLiteral("[退出] 用户 %1 主动退出").arg(it->name));
        if (it->mailbox)
            it->mailbox->requestStop();
    } else {
        emit logMessage(QStringLiteral("[异常] 会话#%1 发送了未知消息类型：%2").arg(id).arg(msgType));
        sendJson(id, chat::errorMessage(QStringLiteral("未知的消息类型：%1").arg(msgType)));
    }
}

void ChatServer::handleLogin(quint64 id, SessionInfo &info, const QJsonObject &obj)
{
    const QString name = obj.value(QStringLiteral("name")).toString().trimmed();

    if (!info.name.isEmpty()) {
        sendJson(id, chat::errorMessage(QStringLiteral("你已经登录过了")));
        return;
    }
    if (name.isEmpty()) {
        sendJson(id, chat::errorMessage(QStringLiteral("昵称不能为空")));
        return;
    }
    if (name.size() > chat::kMaxNickLength) {
        sendJson(id,
                 chat::errorMessage(QStringLiteral("昵称过长（最多 %1 个字符）").arg(chat::kMaxNickLength)));
        return;
    }
    for (auto it = m_sessions.constBegin(); it != m_sessions.constEnd(); ++it) {
        if (it.key() != id && it.value().name.compare(name, Qt::CaseInsensitive) == 0) {
            emit logMessage(QStringLiteral("[拒绝] 会话#%1 使用重复昵称 %2").arg(id).arg(name));
            sendJson(id, chat::errorMessage(QStringLiteral("昵称“%1”已被占用，请换一个").arg(name)));
            return;
        }
    }

    info.name = name;
    emit logMessage(QStringLiteral("[登录] 会话#%1 登录成功，昵称=%2，当前在线 %3 人")
                        .arg(id)
                        .arg(name)
                        .arg(onlineCount()));

    sendJson(id, chat::loginOkMessage(name, userNames()));
    broadcastUserList();
    broadcastSystem(QStringLiteral("%1 加入了聊天室").arg(name));
    emit userListChanged(userNames(), m_totalConnections);
}

void ChatServer::handleBroadcast(quint64 id, const SessionInfo &info, const QJsonObject &obj)
{
    if (info.name.isEmpty()) {
        sendJson(id, chat::errorMessage(QStringLiteral("请先设置昵称并登录")));
        return;
    }
    QString text = obj.value(QStringLiteral("text")).toString();
    if (text.trimmed().isEmpty())
        return;
    if (text.size() > chat::kMaxTextLength)
        text = text.left(chat::kMaxTextLength);

    emit logMessage(QStringLiteral("[广播] %1：%2").arg(info.name, text));

    // 只广播一次，所有在线用户（含发送者）都从服务器收到同一条消息；
    // 客户端不做本地回显，因此不会重复显示，也不会有人收不到。
    broadcastJson(chat::chatMessage(info.name, text));
}

void ChatServer::handlePrivate(quint64 id, const SessionInfo &info, const QJsonObject &obj)
{
    if (info.name.isEmpty()) {
        sendJson(id, chat::errorMessage(QStringLiteral("请先设置昵称并登录")));
        return;
    }

    const QString to = obj.value(QStringLiteral("to")).toString().trimmed();
    QString text = obj.value(QStringLiteral("text")).toString();
    if (to.isEmpty() || text.trimmed().isEmpty()) {
        sendJson(id, chat::errorMessage(QStringLiteral("私聊需要指定接收者且内容不能为空")));
        return;
    }
    if (text.size() > chat::kMaxTextLength)
        text = text.left(chat::kMaxTextLength);

    if (!sendToName(to, chat::chatMessage(info.name, text, chat::nowTime(), to, true))) {
        emit logMessage(QStringLiteral("[私聊失败] %1 -> %2（用户不在线）").arg(info.name, to));
        sendJson(id, chat::errorMessage(QStringLiteral("用户“%1”不在线").arg(to)));
        return;
    }

    // 发送者也收到一份回执，客户端只要统一显示服务器下发的消息即可
    sendJson(id, chat::chatMessage(info.name, text, chat::nowTime(), to, true));
    emit logMessage(QStringLiteral("[私聊] %1 -> %2：%3").arg(info.name, to, text));
}

void ChatServer::sendJson(quint64 id, const QJsonObject &obj)
{
    auto it = m_sessions.find(id);
    if (it == m_sessions.end() || !it->mailbox)
        return;
    it->mailbox->enqueue(obj);
}

bool ChatServer::sendToName(const QString &name, const QJsonObject &obj)
{
    for (auto it = m_sessions.begin(); it != m_sessions.end(); ++it) {
        if (it->name.compare(name, Qt::CaseInsensitive) == 0) {
            if (it->mailbox)
                it->mailbox->enqueue(obj);
            return true;
        }
    }
    return false;
}

void ChatServer::broadcastJson(const QJsonObject &obj, quint64 exceptId)
{
    for (auto it = m_sessions.begin(); it != m_sessions.end(); ++it) {
        if (it.key() == exceptId)
            continue;
        if (it->name.isEmpty())     // 未登录的连接不推送业务消息
            continue;
        if (it->mailbox)
            it->mailbox->enqueue(obj);
    }
}

void ChatServer::broadcastUserList()
{
    broadcastJson(chat::userListMessage(userNames()));
}

void ChatServer::broadcastSystem(const QString &text)
{
    broadcastJson(chat::systemMessage(text));
}

// ---------------------------------------------------------------- SessionRunnable

SessionRunnable::SessionRunnable(quint64 id, qintptr socketDescriptor, SessionMailboxPtr mailbox,
                                 ChatServer *server)
    : m_id(id)
    , m_descriptor(socketDescriptor)
    , m_mailbox(mailbox)
    , m_server(server)
{
    setAutoDelete(true);
}

void SessionRunnable::run()
{
    // 本函数运行在线程池的工作线程中：
    // ClientSession 在这里构造，它的 QTcpSocket 也属于这个线程。
    ClientSession session(m_id, m_mailbox);
    QObject::connect(&session, &ClientSession::lineReceived, m_server, &ChatServer::handleLine,
                     Qt::QueuedConnection);
    QObject::connect(&session, &ClientSession::socketClosed, m_server, &ChatServer::handleSessionClosed,
                     Qt::QueuedConnection);

    session.runSession(m_descriptor);   // 阻塞，直到对端断开或服务器要求停止
}
