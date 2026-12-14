#ifndef CHAT_PROTOCOL_H
#define CHAT_PROTOCOL_H

// 聊天室通信协议（服务器与客户端共用）
// 一条消息 = 一行紧凑 JSON，以 '\n' 作为分帧符。
// 这样才能解决 TCP 粘包/拆包问题：接收端按 '\n' 切分，得到完整的一帧后再解析 JSON。

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QTime>

namespace chat {

inline constexpr quint16 kDefaultPort = 8888;
inline constexpr int kMaxNickLength = 16;
inline constexpr int kMaxTextLength = 2000;

namespace type {
inline QString Login()    { return QStringLiteral("login"); }      // 客户端 -> 服务器：登录
inline QString LoginOk()  { return QStringLiteral("login_ok"); }   // 服务器 -> 客户端：登录成功
inline QString UserList() { return QStringLiteral("user_list"); }  // 服务器 -> 客户端：在线用户列表
inline QString Chat()     { return QStringLiteral("chat"); }       // 双向：聊天/广播消息
inline QString Private()  { return QStringLiteral("private"); }    // 客户端 -> 服务器：私聊请求
inline QString System()   { return QStringLiteral("system"); }     // 服务器 -> 客户端：系统提示
inline QString Error()    { return QStringLiteral("error"); }      // 服务器 -> 客户端：错误提示
inline QString Logout()   { return QStringLiteral("logout"); }     // 客户端 -> 服务器：主动退出
} // namespace type

inline QString nowTime()
{
    return QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
}

inline QJsonObject make(const QString &type)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("type"), type);
    return obj;
}

// 把 JSON 编码成一帧（末尾加 '\n'）
inline QByteArray encodeLine(const QJsonObject &obj)
{
    QByteArray data = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    data.append('\n');
    return data;
}

inline QJsonObject loginMessage(const QString &name)
{
    QJsonObject obj = make(type::Login());
    obj.insert(QStringLiteral("name"), name);
    return obj;
}

inline QJsonObject loginOkMessage(const QString &name, const QStringList &users)
{
    QJsonObject obj = make(type::LoginOk());
    obj.insert(QStringLiteral("name"), name);
    obj.insert(QStringLiteral("users"), QJsonArray::fromStringList(users));
    obj.insert(QStringLiteral("online"), users.size());
    return obj;
}

inline QJsonObject userListMessage(const QStringList &users)
{
    QJsonObject obj = make(type::UserList());
    obj.insert(QStringLiteral("users"), QJsonArray::fromStringList(users));
    obj.insert(QStringLiteral("online"), users.size());
    return obj;
}

inline QJsonObject chatMessage(const QString &from, const QString &text,
                               const QString &time = nowTime(),
                               const QString &to = QString(),
                               bool priv = false)
{
    QJsonObject obj = make(type::Chat());
    obj.insert(QStringLiteral("from"), from);
    obj.insert(QStringLiteral("text"), text);
    obj.insert(QStringLiteral("time"), time);
    if (priv) {
        obj.insert(QStringLiteral("private"), true);
        obj.insert(QStringLiteral("to"), to);
    }
    return obj;
}

inline QJsonObject systemMessage(const QString &text)
{
    QJsonObject obj = make(type::System());
    obj.insert(QStringLiteral("text"), text);
    obj.insert(QStringLiteral("time"), nowTime());
    return obj;
}

inline QJsonObject errorMessage(const QString &text)
{
    QJsonObject obj = make(type::Error());
    obj.insert(QStringLiteral("text"), text);
    return obj;
}

inline QJsonObject broadcastRequest(const QString &text)
{
    QJsonObject obj = make(type::Chat());
    obj.insert(QStringLiteral("text"), text);
    return obj;
}

inline QJsonObject privateRequest(const QString &to, const QString &text)
{
    QJsonObject obj = make(type::Private());
    obj.insert(QStringLiteral("to"), to);
    obj.insert(QStringLiteral("text"), text);
    return obj;
}

// TCP 字节流分帧器：把任意切分的字节流还原成一行一条完整 JSON
class LineFramer
{
public:
    void append(const QByteArray &data) { m_buffer.append(data); }

    bool next(QByteArray &line)
    {
        const int idx = m_buffer.indexOf('\n');
        if (idx < 0) {
            if (m_buffer.size() > (1 << 20))   // 1MB 仍未出现换行，视为异常数据，直接丢弃
                m_buffer.clear();
            return false;
        }
        line = m_buffer.left(idx).trimmed();
        m_buffer.remove(0, idx + 1);
        return true;
    }

    void clear() { m_buffer.clear(); }

private:
    QByteArray m_buffer;
};

} // namespace chat

#endif // CHAT_PROTOCOL_H
