#include "serverwindow.h"
#include "protocol.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("ChatRoomServer"));
    QApplication::setOrganizationName(QStringLiteral("DGUT-Qt-Lab4"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("多线程聊天室服务器（QTcpServer + QThreadPool）"));
    parser.addHelpOption();
    QCommandLineOption portOption(QStringList {QStringLiteral("p"), QStringLiteral("port")},
                                  QStringLiteral("监听端口"),
                                  QStringLiteral("port"),
                                  QString::number(chat::kDefaultPort));
    QCommandLineOption autoOption(QStringList {QStringLiteral("a"), QStringLiteral("autostart")},
                                  QStringLiteral("启动后自动开始监听（调试/录屏用）"));
    parser.addOption(portOption);
    parser.addOption(autoOption);
    parser.process(app);

    ServerWindow window;
    window.setPort(static_cast<quint16>(parser.value(portOption).toUShort()));
    window.show();

    if (parser.isSet(autoOption))
        window.startServer(static_cast<quint16>(parser.value(portOption).toUShort()));

    return app.exec();
}
