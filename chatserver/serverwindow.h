#ifndef SERVERWINDOW_H
#define SERVERWINDOW_H

#include <QFile>
#include <QWidget>

class ChatServer;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTextBrowser;

class ServerWindow : public QWidget
{
    Q_OBJECT
public:
    explicit ServerWindow(QWidget *parent = nullptr);
    ~ServerWindow() override;

    void setPort(quint16 port);
    void startServer(quint16 port);

private slots:
    void toggleServer();
    void appendLog(const QString &text);
    void refreshUserPanel(const QStringList &users, int totalConnections);

private:
    void applyStyle();
    void updateStatusUi();

    ChatServer *m_server = nullptr;
    QSpinBox *m_portBox = nullptr;
    QPushButton *m_toggleBtn = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_onlineLabel = nullptr;
    QListWidget *m_userList = nullptr;
    QTextBrowser *m_logView = nullptr;
    QFile m_logFile;
};

#endif // SERVERWINDOW_H
