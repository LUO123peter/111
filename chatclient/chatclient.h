#ifndef CHATCLIENT_H
#define CHATCLIENT_H

// ChatClient：客户端的网络层对象（Qt 多线程的第二种写法：moveToThread）
//
//   ClientWindow(主线程, 界面)  <--信号/槽(队列连接)-->  ChatClient(工作线程, QTcpSocket)
//
//   * ChatClient 在构造后被 moveToThread(workerThread)，
//     因此 connectToHost / write / readAll 全部发生在工作线程，
//     界面线程只做显示，收发网络数据不会让界面卡死。
//   * 界面线程通过 emit requestConnect / requestSend 把活交给工作线程，
//     QTcpSocket 的 readyRead、disconnected、errorOccurred 信号再排队回到界面线程。

#include <QAbstractSocket>
#include <QJsonObject>
#include <QObject>

#include "protocol.h"

class QTcpSocket;

class ChatClient : public QObject
{
    Q_OBJECT
public:
    explicit ChatClient(QObject *parent = nullptr);
    ~ChatClient() override;

public slots:
    // 以下槽函数都在工作线程中执行
    void openConnection(const QString &host, quint16 port);
    void sendJson(const QJsonObject &obj);
    void closeConnection();

signals:
    void connected();
    void disconnected(const QString &reason);
    void jsonReceived(const QJsonObject &obj);
    void logMessage(const QString &text);

private slots:
    void onConnected();
    void onDisconnected();
    void onReadyRead();
    void onSocketError(QAbstractSocket::SocketError error);

private:
    void ensureSocket();
    void reportDisconnected(const QString &reason);

    QTcpSocket *m_socket = nullptr;
    chat::LineFramer m_framer;
    bool m_reported = false;
    bool m_manualClose = false;
};

#endif // CHATCLIENT_H
