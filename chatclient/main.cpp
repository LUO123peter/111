#include "clientwindow.h"
#include "protocol.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("ChatRoomClient"));
    QApplication::setOrganizationName(QStringLiteral("DGUT-Qt-Lab4"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("多线程聊天室客户端（界面线程 + 网络线程）"));
    parser.addHelpOption();

    QCommandLineOption hostOption(QStringLiteral("host"), QStringLiteral("服务器地址"),
                                  QStringLiteral("host"), QStringLiteral("127.0.0.1"));
    QCommandLineOption portOption(QStringList {QStringLiteral("p"), QStringLiteral("port")},
                                  QStringLiteral("服务器端口"), QStringLiteral("port"),
                                  QString::number(chat::kDefaultPort));
    QCommandLineOption nameOption(QStringList {QStringLiteral("n"), QStringLiteral("name")},
                                  QStringLiteral("昵称"), QStringLiteral("name"));
    QCommandLineOption connectOption(QStringList {QStringLiteral("c"), QStringLiteral("connect")},
                                     QStringLiteral("启动后自动连接（演示/录屏用）"));
    QCommandLineOption sendOption(QStringLiteral("send"), QStringLiteral("登录成功后自动发送的消息"),
                                  QStringLiteral("text"));
    QCommandLineOption toOption(QStringLiteral("to"), QStringLiteral("自动发送的接收者（默认广播）"),
                                QStringLiteral("name"));
    QCommandLineOption quitOption(QStringLiteral("quit-after"),
                                  QStringLiteral("若干毫秒后自动退出（测试用）"),
                                  QStringLiteral("ms"));
    QCommandLineOption reconnectOption(QStringLiteral("auto-reconnect"),
                                       QStringLiteral("断线后自动重连"));

    parser.addOption(hostOption);
    parser.addOption(portOption);
    parser.addOption(nameOption);
    parser.addOption(connectOption);
    parser.addOption(sendOption);
    parser.addOption(toOption);
    parser.addOption(quitOption);
    parser.addOption(reconnectOption);
    parser.process(app);

    ClientWindow window;
    window.setServerInfo(parser.value(hostOption),
                         static_cast<quint16>(parser.value(portOption).toUShort()),
                         parser.value(nameOption));
    window.setAutoReconnect(parser.isSet(reconnectOption));
    window.show();

    if (parser.isSet(sendOption))
        window.autoSend(parser.value(sendOption), parser.value(toOption));
    if (parser.isSet(connectOption))
        QTimer::singleShot(200, &window, &ClientWindow::connectNow);
    if (parser.isSet(quitOption))
        window.quitAfter(parser.value(quitOption).toInt());

    return app.exec();
}
