#include "serverwindow.h"
#include "chatserver.h"
#include "protocol.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStyle>
#include <QTextBrowser>
#include <QVBoxLayout>

ServerWindow::ServerWindow(QWidget *parent)
    : QWidget(parent)
{
    setWindowTitle(QStringLiteral("聊天室服务器"));
    resize(940, 620);

    m_server = new ChatServer(this);

    // ---------------- 顶部控制区 ----------------
    m_portBox = new QSpinBox(this);
    m_portBox->setRange(1024, 65535);
    m_portBox->setValue(chat::kDefaultPort);

    m_toggleBtn = new QPushButton(QStringLiteral("启动服务"), this);
    m_toggleBtn->setMinimumWidth(110);
    connect(m_toggleBtn, &QPushButton::clicked, this, &ServerWindow::toggleServer);

    m_statusLabel = new QLabel(this);
    m_onlineLabel = new QLabel(this);

    auto *topLayout = new QHBoxLayout;
    topLayout->addWidget(new QLabel(QStringLiteral("监听端口"), this));
    topLayout->addWidget(m_portBox);
    topLayout->addWidget(m_toggleBtn);
    topLayout->addSpacing(18);
    topLayout->addWidget(m_statusLabel);
    topLayout->addStretch();
    topLayout->addWidget(m_onlineLabel);

    // ---------------- 日志区 ----------------
    m_logView = new QTextBrowser(this);
    m_logView->setFont(QFont(QStringLiteral("Consolas"), 10));
    m_logView->setOpenLinks(false);
    m_logView->setLineWrapMode(QTextBrowser::WidgetWidth);

    auto *clearBtn = new QPushButton(QStringLiteral("清空日志"), this);
    clearBtn->setObjectName(QStringLiteral("plainButton"));
    connect(clearBtn, &QPushButton::clicked, m_logView, &QTextBrowser::clear);

    auto *logHeader = new QHBoxLayout;
    logHeader->addWidget(new QLabel(QStringLiteral("服务器日志"), this));
    logHeader->addStretch();
    logHeader->addWidget(clearBtn);

    auto *logLayout = new QVBoxLayout;
    logLayout->addLayout(logHeader);
    logLayout->addWidget(m_logView, 1);
    auto *logPanel = new QWidget(this);
    logPanel->setLayout(logLayout);

    // ---------------- 在线用户区 ----------------
    m_userList = new QListWidget(this);

    auto *userLayout = new QVBoxLayout;
    userLayout->addWidget(new QLabel(QStringLiteral("在线用户"), this));
    userLayout->addWidget(m_userList, 1);
    auto *hint = new QLabel(QStringLiteral("提示：客户端异常退出后，\n该列表会立即刷新。"), this);
    hint->setStyleSheet(QStringLiteral("color:#8a8f99;"));
    userLayout->addWidget(hint);
    auto *userPanel = new QWidget(this);
    userPanel->setLayout(userLayout);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->addWidget(logPanel);
    splitter->addWidget(userPanel);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({700, 220});

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->addLayout(topLayout);
    mainLayout->addWidget(splitter, 1);

    connect(m_server, &ChatServer::logMessage, this, &ServerWindow::appendLog);
    connect(m_server, &ChatServer::userListChanged, this, &ServerWindow::refreshUserPanel);

    // 日志文件：方便把运行证据写进实验报告
    m_logFile.setFileName(QCoreApplication::applicationDirPath() + QStringLiteral("/server.log"));
    if (m_logFile.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        m_logFile.write(QStringLiteral("\n===== 服务器进程启动 =====\n").toUtf8());

    applyStyle();
    updateStatusUi();
    appendLog(QStringLiteral("[状态] 服务器未启动，请点击“启动服务”"));
}

ServerWindow::~ServerWindow()
{
    if (m_logFile.isOpen())
        m_logFile.close();
}

void ServerWindow::applyStyle()
{
    setStyleSheet(QStringLiteral(
        "QWidget{background:#f6f7f9;color:#20242b;font-size:13px;}"
        "QTextBrowser,QListWidget{background:#ffffff;border:1px solid #dcdfe5;border-radius:8px;padding:4px;}"
        "QPushButton{background:#3b82f6;color:#ffffff;border:none;border-radius:6px;padding:7px 16px;}"
        "QPushButton:hover{background:#2f74e0;}"
        "QPushButton#plainButton{background:#e8eaef;color:#333a45;}"
        "QPushButton#plainButton:hover{background:#dcdfe5;}"
        "QPushButton#stopButton{background:#ef4444;}"
        "QPushButton#stopButton:hover{background:#dc2626;}"
        "QSpinBox{background:#ffffff;border:1px solid #dcdfe5;border-radius:6px;padding:5px 8px;min-width:80px;}"));
}

void ServerWindow::setPort(quint16 port)
{
    m_portBox->setValue(port);
}

void ServerWindow::startServer(quint16 port)
{
    m_portBox->setValue(port);
    if (m_server->isListening())
        return;
    if (!m_server->startServer(port)) {
        updateStatusUi();
        QMessageBox::warning(this, QStringLiteral("启动失败"),
                             QStringLiteral("端口 %1 启动失败：\n%2").arg(port).arg(m_server->errorString()));
        return;
    }
    updateStatusUi();
}

void ServerWindow::toggleServer()
{
    if (m_server->isListening()) {
        m_server->stopServer();
        appendLog(QStringLiteral("[状态] 服务器已停止，端口已释放，可以重新启动"));
    } else {
        startServer(static_cast<quint16>(m_portBox->value()));
        return;
    }
    updateStatusUi();
}

void ServerWindow::updateStatusUi()
{
    const bool running = m_server->isListening();
    if (running) {
        m_statusLabel->setText(QStringLiteral("● 运行中  0.0.0.0:%1").arg(m_server->serverPort()));
        m_statusLabel->setStyleSheet(QStringLiteral("color:#15803d;font-weight:600;"));
        m_toggleBtn->setText(QStringLiteral("停止服务"));
        m_toggleBtn->setObjectName(QStringLiteral("stopButton"));
        m_portBox->setEnabled(false);
    } else {
        m_statusLabel->setText(QStringLiteral("● 未启动"));
        m_statusLabel->setStyleSheet(QStringLiteral("color:#b91c1c;font-weight:600;"));
        m_toggleBtn->setText(QStringLiteral("启动服务"));
        m_toggleBtn->setObjectName(QStringLiteral("plainButton"));
        m_portBox->setEnabled(true);
    }
    // objectName 改变后需要重新应用样式表
    m_toggleBtn->style()->unpolish(m_toggleBtn);
    m_toggleBtn->style()->polish(m_toggleBtn);
    refreshUserPanel(m_server->onlineUsers(), m_server->totalConnections());
}

void ServerWindow::refreshUserPanel(const QStringList &users, int totalConnections)
{
    m_userList->clear();
    for (const QString &name : users)
        m_userList->addItem(name);

    m_onlineLabel->setText(QStringLiteral("在线用户：%1    累计连接：%2")
                               .arg(users.size())
                               .arg(totalConnections));
}

void ServerWindow::appendLog(const QString &text)
{
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));

    QString color = QStringLiteral("#20242b");
    if (text.contains(QStringLiteral("[错误]")) || text.contains(QStringLiteral("[异常]"))
        || text.contains(QStringLiteral("[拒绝]")) || text.contains(QStringLiteral("失败")))
        color = QStringLiteral("#c0392b");
    else if (text.contains(QStringLiteral("[广播]")))
        color = QStringLiteral("#1d4ed8");
    else if (text.contains(QStringLiteral("[私聊]")))
        color = QStringLiteral("#7e22ce");
    else if (text.contains(QStringLiteral("[登录]")) || text.contains(QStringLiteral("[连接]")))
        color = QStringLiteral("#047857");
    else if (text.contains(QStringLiteral("[状态]")))
        color = QStringLiteral("#b45309");

    m_logView->append(QStringLiteral("<span style='color:#9aa0a6;'>[%1]</span> "
                                     "<span style='color:%2;'>%3</span>")
                          .arg(stamp, color, text.toHtmlEscaped()));

    if (m_logFile.isOpen()) {
        m_logFile.write(QStringLiteral("[%1] %2\n").arg(stamp, text).toUtf8());
        m_logFile.flush();
    }
}
