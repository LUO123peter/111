#ifndef CLIENTWINDOW_H
#define CLIENTWINDOW_H

#include <QJsonObject>
#include <QStringList>
#include <QWidget>

class ChatClient;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTextBrowser;
class QThread;

class ClientWindow : public QWidget
{
    Q_OBJECT
public:
    explicit ClientWindow(QWidget *parent = nullptr);
    ~ClientWindow() override;

    void setServerInfo(const QString &host, quint16 port, const QString &nick);
    void connectNow();                                   // 调试用：自动按下“连接”
    void autoSend(const QString &text, const QString &to); // 调试用：登录成功后自动发一条消息
    void quitAfter(int ms);                              // 调试用：若干毫秒后自动退出
    void setAutoReconnect(bool on) { m_autoReconnect = on; }

signals:
    void requestConnect(const QString &host, quint16 port);
    void requestSend(const QJsonObject &obj);
    void requestClose();

private slots:
    void onConnectButtonClicked();
    void onConnected();
    void onDisconnected(const QString &reason);
    void onJsonReceived(const QJsonObject &obj);
    void onUserListReceived(const QStringList &users);
    void sendCurrentInput();
    void sendAutoMessage();
    void appendNotice(const QString &text, const QString &color = QStringLiteral("#8a8f99"));

private:
    void applyStyle();
    void buildUi();
    void setUiConnected(bool connected);
    void displayChat(const QJsonObject &obj);

    ChatClient *m_worker = nullptr;
    QThread *m_thread = nullptr;

    QLineEdit *m_hostEdit = nullptr;
    QSpinBox *m_portBox = nullptr;
    QLineEdit *m_nickEdit = nullptr;
    QPushButton *m_connectBtn = nullptr;
    QTextBrowser *m_chatView = nullptr;
    QListWidget *m_userList = nullptr;
    QComboBox *m_targetBox = nullptr;
    QLineEdit *m_inputEdit = nullptr;
    QPushButton *m_sendBtn = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_onlineLabel = nullptr;

    QString m_nick;
    QString m_serverDesc;
    bool m_loggedIn = false;
    bool m_connecting = false;

    QString m_autoText;
    QString m_autoTo;
    bool m_autoSent = false;
    bool m_autoReconnect = false;
};

#endif // CLIENTWINDOW_H
