#ifndef CLIENTSESSION_H
#define CLIENTSESSION_H

// 一个客户端连接涉及的线程模型
//
//   ChatServer(主线程)  ──投递──▶  SessionMailbox（加锁队列，跨线程共享）
//                                        │
//                                        ▼ 工作线程取出并 write()
//   QThreadPool 工作线程：SessionRunnable → ClientSession → QTcpSocket
//                                        │
//                                        ▼ 信号(队列连接)
//   ChatServer(主线程)  ◀── lineReceived / socketClosed
//
// 关键点：
//   * 主线程从不持有工作线程里 QObject 的裸指针（那种指针一旦对方先销毁就会变成野指针，
//     客户端异常断开时尤其明显），只持有一个线程安全的 SessionMailbox。
//   * 一个 socket 的 read/write 全部发生在它所属的工作线程里，没有“跨线程操作 socket”。
//   * 会话表、用户名等业务数据只在主线程读写，因此不需要额外的业务锁。

#include <QByteArray>
#include <QJsonObject>
#include <QMutex>
#include <QObject>
#include <QQueue>
#include <QSharedPointer>

// 线程安全的发送信箱：主线程投递待发消息，工作线程取出后写入 socket
class SessionMailbox
{
public:
    void enqueue(const QJsonObject &obj);
    void requestStop();

    // 取走全部待发帧；返回 true 表示已被要求停止
    bool takeAll(QQueue<QByteArray> &out);

private:
    QMutex m_mutex;
    QQueue<QByteArray> m_queue;
    bool m_stop = false;
};

using SessionMailboxPtr = QSharedPointer<SessionMailbox>;

// 一个连接在工作线程中的读端：负责收数据、拆帧、上报
class ClientSession : public QObject
{
    Q_OBJECT
public:
    ClientSession(quint64 id, SessionMailboxPtr mailbox, QObject *parent = nullptr);
    ~ClientSession() override;

    // 阻塞式收发循环，只能在 socket 所属的工作线程中调用
    void runSession(qintptr socketDescriptor);

signals:
    void lineReceived(quint64 id, const QString &line);
    void socketClosed(quint64 id);

private:
    quint64 m_id;
    SessionMailboxPtr m_mailbox;
};

#endif // CLIENTSESSION_H
