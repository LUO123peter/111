#ifndef CHATSERVER_H
#define CHATSERVER_H

// ChatServer：聊天室服务器
//
// 结构：
//   ChatServer(主线程, 继承 QTcpServer)     —— accept 连接、维护会话表、处理业务逻辑
//     └─ QThreadPool                       —— 每接入一个客户端就投递一个 SessionRunnable
//          └─ SessionRunnable(QRunnable)   —— 在工作线程中创建 ClientSession 并阻塞收发
//               └─ ClientSession(QObject + QTcpSocket)
//
// 跨线程通信方式：
//   工作线程 → 主线程：ClientSession::lineReceived / socketClosed（Qt::QueuedConnection）
//   主线程 → 工作线程：SessionMailbox（QMutex 保护的发送队列），由工作线程取走并 write()
//   主线程从不保存工作线程中 QObject 的裸指针，只保存共享的 SessionMailbox。

#include "clientsession.h"

#include <QHash>
#include <QJsonObject>
#include <QRunnable>
#include <QStringList>
#include <QTcpServer>

class QThreadPool;

class ChatServer : public QTcpServer
{
    Q_OBJECT
public:
    explicit ChatServer(QObject *parent = nullptr);
    ~ChatServer() override;

    bool startServer(quint16 port);
    void stopServer();

    QStringList onlineUsers() const;
    int onlineCount() const { return onlineUsers().size(); }
    int totalConnections() const { return m_totalConnections; }

signals:
    void logMessage(const QString &text);
    void userListChanged(const QStringList &users, int totalConnections);

public slots:
    // 由工作线程以队列连接方式投递到主线程执行
    void handleLine(quint64 id, const QString &line);
    void handleSessionClosed(quint64 id);

protected:
    void incomingConnection(qintptr socketDescriptor) override;

private:
    struct SessionInfo
    {
        SessionMailboxPtr mailbox;   // 线程安全的发送信箱
        QString name;                // 空字符串表示尚未登录
    };

    void sendJson(quint64 id, const QJsonObject &obj);
    bool sendToName(const QString &name, const QJsonObject &obj);
    void broadcastJson(const QJsonObject &obj, quint64 exceptId = 0);
    void broadcastUserList();
    void broadcastSystem(const QString &text);
    void handleLogin(quint64 id, SessionInfo &info, const QJsonObject &obj);
    void handleBroadcast(quint64 id, const SessionInfo &info, const QJsonObject &obj);
    void handlePrivate(quint64 id, const SessionInfo &info, const QJsonObject &obj);
    QStringList userNames() const;

    QHash<quint64, SessionInfo> m_sessions;
    quint64 m_nextSessionId = 1;
    int m_totalConnections = 0;
    QThreadPool *m_pool = nullptr;
};

// 把一次客户端连接包装成 QRunnable，交给线程池执行
class SessionRunnable : public QRunnable
{
public:
    SessionRunnable(quint64 id, qintptr socketDescriptor, SessionMailboxPtr mailbox, ChatServer *server);
    void run() override;

private:
    quint64 m_id;
    qintptr m_descriptor;
    SessionMailboxPtr m_mailbox;
    ChatServer *m_server;
};

#endif // CHATSERVER_H
