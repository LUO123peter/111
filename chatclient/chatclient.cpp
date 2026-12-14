#include "chatclient.h"

#include <QAbstractSocket>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QTcpSocket>
#include <QTimer>

ChatClient::ChatClient(QObject *parent)
    : QObject(parent)
{
}

ChatClient::~ChatClient() = default;

void ChatClient::ensureSocket()
{
    if (m_socket)
        return;
    // 在 moveToThread 之后的线程里第一次调用 openConnection 时才创建 socket，
    // 保证 socket 的对象线程归属就是工作线程。
    m_socket = new QTcpSocket(this);
    connect(m_socket, &QTcpSocket::connected, this, &ChatClient::onConnected);
    connect(m_socket, &QTcpSocket::disconnected, this, &ChatClient::onDisconnected);
    connect(m_socket, &QTcpSocket::readyRead, this, &ChatClient::onReadyRead);
    connect(m_socket, &QTcpSocket::errorOccurred, this, &ChatClient::onSocketError);
}

void ChatClient::openConnection(const QString &host, quint16 port)
{
    ensureSocket();
    m_reported = false;
    m_manualClose = false;
    m_framer.clear();

    if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->abort();
    }

    emit logMessage(QStringLiteral("[网络] 正在连接 %1:%2 ...").arg(host).arg(port));
    m_socket->connectToHost(host, port);

    // 连接超时保护：5 秒还没连上就放弃并提示
    QTimer::singleShot(5000, m_socket, [this] {
        if (m_socket && m_socket->state() != QAbstractSocket::ConnectedState) {
            m_socket->abort();
            reportDisconnected(QStringLiteral("连接超时（5 秒内未连上服务器）"));
        }
    });
}

void ChatClient::closeConnection()
{
    m_manualClose = true;
    if (m_socket && m_socket->state() != QAbstractSocket::UnconnectedState)
        m_socket->disconnectFromHost();
}

void ChatClient::sendJson(const QJsonObject &obj)
{
    if (!m_socket || m_socket->state() != QAbstractSocket::ConnectedState) {
        emit logMessage(QStringLiteral("[网络] 当前未连接，消息未发送"));
        return;
    }
    m_socket->write(chat::encodeLine(obj));
    m_socket->flush();
}

void ChatClient::reportDisconnected(const QString &reason)
{
    if (m_reported)
        return;
    m_reported = true;
    emit disconnected(reason);
}

void ChatClient::onConnected()
{
    m_reported = false;
    emit logMessage(QStringLiteral("[网络] 已连接到服务器"));
    emit connected();
}

void ChatClient::onDisconnected()
{
    const QString reason = m_manualClose ? QStringLiteral("已主动断开与服务端的连接")
                                         : QStringLiteral("与服务器的连接已断开");
    emit logMessage(QStringLiteral("[网络] %1").arg(reason));
    reportDisconnected(reason);
}

void ChatClient::onSocketError(QAbstractSocket::SocketError error)
{
    Q_UNUSED(error)
    const QString msg = m_socket ? m_socket->errorString() : QStringLiteral("未知网络错误");
    emit logMessage(QStringLiteral("[网络错误] %1").arg(msg));

    if (m_socket && m_socket->state() == QAbstractSocket::UnconnectedState)
        reportDisconnected(QStringLiteral("连接失败：%1").arg(msg));
}

void ChatClient::onReadyRead()
{
    m_framer.append(m_socket->readAll());
    QByteArray line;
    while (m_framer.next(line)) {
        if (line.isEmpty())
            continue;
        QJsonParseError err {};
        const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            emit logMessage(QStringLiteral("[协议] 收到无法解析的数据：%1").arg(err.errorString()));
            continue;
        }
        emit jsonReceived(doc.object());
    }
}
