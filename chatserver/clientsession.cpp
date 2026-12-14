#include "clientsession.h"
#include "protocol.h"

#include <QAbstractSocket>
#include <QMutexLocker>
#include <QTcpSocket>

// ---------------------------------------------------------------- SessionMailbox

void SessionMailbox::enqueue(const QJsonObject &obj)
{
    QMutexLocker locker(&m_mutex);
    m_queue.enqueue(chat::encodeLine(obj));
}

void SessionMailbox::requestStop()
{
    QMutexLocker locker(&m_mutex);
    m_stop = true;
}

bool SessionMailbox::takeAll(QQueue<QByteArray> &out)
{
    QMutexLocker locker(&m_mutex);
    out.swap(m_queue);
    return m_stop;
}

// ---------------------------------------------------------------- ClientSession

ClientSession::ClientSession(quint64 id, SessionMailboxPtr mailbox, QObject *parent)
    : QObject(parent)
    , m_id(id)
    , m_mailbox(mailbox)
{
}

ClientSession::~ClientSession() = default;

void ClientSession::runSession(qintptr socketDescriptor)
{
    // socket 在工作线程中构造，生命周期与本次会话一致，读写都只发生在本线程
    QTcpSocket socket;

    if (!socket.setSocketDescriptor(socketDescriptor)) {
        emit socketClosed(m_id);
        return;
    }

    chat::LineFramer framer;
    bool stopping = false;

    while (!stopping) {
        // 1) 先把主线程投递过来的消息写出去
        QQueue<QByteArray> pending;
        stopping = m_mailbox->takeAll(pending);
        while (!pending.isEmpty()) {
            const QByteArray frame = pending.dequeue();
            if (socket.write(frame) < 0) {
                stopping = true;
                break;
            }
        }
        socket.flush();
        if (stopping)
            break;

        // 2) 等待可读（40ms 超时，用于周期性检查停止标志，实测对交互延迟没有影响）
        if (socket.bytesAvailable() == 0)
            socket.waitForReadyRead(40);

        const QByteArray chunk = socket.readAll();
        if (!chunk.isEmpty()) {
            framer.append(chunk);
            QByteArray line;
            while (framer.next(line)) {
                if (!line.isEmpty())
                    emit lineReceived(m_id, QString::fromUtf8(line));
            }
        }

        // 3) 对端异常断开（进程被杀、网线拔掉、RST）时状态会变成 UnconnectedState
        if (socket.state() == QAbstractSocket::UnconnectedState) {
            const QByteArray rest = socket.readAll();
            if (!rest.isEmpty()) {
                framer.append(rest);
                QByteArray line;
                while (framer.next(line)) {
                    if (!line.isEmpty())
                        emit lineReceived(m_id, QString::fromUtf8(line));
                }
            }
            break;
        }
    }

    socket.disconnectFromHost();
    if (socket.state() != QAbstractSocket::UnconnectedState)
        socket.waitForDisconnected(200);

    emit socketClosed(m_id);
}
