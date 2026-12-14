# Qt 多线程多用户聊天室（实验四）

东莞理工学院《Qt 应用程序开发》实验四：多线程程序设计。
subdirs 工程：`chatserver`（服务器）+ `chatclient`（客户端），共用 `shared/protocol.h` 协议定义。

- Qt 版本：**Qt 6.11.2 (MinGW 13.1 64-bit)**，qmake 工程，可直接用 Qt Creator 打开 `ChatRoom.pro`
- 已编译并部署好的可执行文件：
  - `build/chatserver/release/chatserver.exe`
  - `build/chatclient/release/chatclient.exe`
  - 两者目录内已用 `windeployqt` 放好 Qt 运行库，双击即可运行（独立运行不再依赖 Qt Creator）

---

## 1. 功能实现

| 要求 | 实现情况 |
| --- | --- |
| 客户机/服务器模型 | QTcpServer + QTcpSocket，JSON 行协议 |
| 消息广播给所有成员 | 服务器统一分发，**客户端不做本地回显**，所以不会重复也不会遗漏 |
| 私发消息（选做） | 完成：`type=private`，服务器按昵称查会话表中转；发送方收到回执，第三方收不到 |
| 线程池（选做） | 完成：`QThreadPool` + `QRunnable`，每个连接占用一个工作线程；线程池上限 = max(8, 核数×2) |
| 服务器启动/停止状态 | 顶部状态灯（绿=运行中/红=未启动）、启动失败弹窗提示、端口输入框自动禁用 |
| 客户端连接失败/服务器断开提示 | 连接 5 秒超时提示、连接被拒绝提示、服务器宕机时红字“与服务器的连接已断开” |
| 多客户端加入/退出用户列表一致 | 每次 join/leave 由服务器重算并广播完整 `user_list` |
| 某一客户端异常退出不崩溃 | 工作线程检测到 UnconnectedState 后清理会话并广播新列表（见第 5 节的踩坑记录） |
| 收发消息界面不卡死 | socket 读写全在工作线程，界面线程只负责显示 |
| 额外功能 | 昵称去重校验、消息长度限制、非法 JSON 容错、服务器日志文件 `server.log`、客户端断线自动重连（`--auto-reconnect`） |

---

## 2. 线程模型（对象所属线程 + 跨线程通信）

### 服务器

```
主线程
 └─ ChatServer : QTcpServer           监听、会话表 m_sessions、全部业务逻辑
     └─ QThreadPool（上线 48 个线程）
          └─ SessionRunnable : QRunnable         run() 在工作线程执行
               └─ ClientSession : QObject       在工作线程构造
                    └─ QTcpSocket               只在本线程 read/write
```

| 对象 | 所属线程 | 说明 |
| --- | --- | --- |
| ChatServer | 主线程 | 只有它访问 `m_sessions`、用户名等业务数据，天然无竞争 |
| SessionRunnable | 线程池工作线程 | `incomingConnection(qintptr)` 里 `m_pool->start()` 投递 |
| ClientSession / QTcpSocket | 线程池工作线程 | 在 `run()` 里 new/构造，socket 用 `setSocketDescriptor()` 接管描述符 |
| SessionMailbox | 跨线程共享（`QSharedPointer` + `QMutex`） | 主线程投递待发消息，工作线程取走写 socket |

- **工作线程 → 主线程**：`ClientSession::lineReceived` / `socketClosed` 用 `Qt::QueuedConnection` 投递到 `ChatServer::handleLine` / `handleSessionClosed`，业务处理回到主线程串行执行。
- **主线程 → 工作线程**：不发信号给 socket，而是把 JSON 帧塞进该会话的 `SessionMailbox`，工作线程循环（40 ms 周期）取走并 `write()`。**写操作永远发生在 socket 所属线程**，不会出现“跨线程操作 socket”。

### 客户端（另一种写法：moveToThread）

```
主线程 ClientWindow（界面）
   │ 信号 requestConnect / requestSend（队列连接）
   ▼
工作线程 ChatClient（QObject，moveToThread 到 QThread）
   └─ QTcpSocket，connectToHost / write / readAll 都在这个线程
   │ 信号 connected / disconnected / jsonReceived（队列连接）
   ▲
主线程 ClientWindow 显示
```

`QTcpSocket` 是在 `openConnection()` 里（已经 `moveToThread` 之后）才创建的，保证对象线程归属正确；`readyRead` 使用事件循环，界面因此在网络阻塞时也不会卡。

---

## 3. 通信协议

一行一条紧凑 JSON，以 `\n` 分帧（`chat::LineFramer` 解决粘包/拆包）。

| 方向 | 消息 |
| --- | --- |
| C→S | `{"type":"login","name":"Alice"}` |
| S→C | `{"type":"login_ok","name":"Alice","users":[...],"online":3}` |
| S→C | `{"type":"user_list","users":[...],"online":3}` |
| C→S | `{"type":"chat","text":"..."}`（广播） |
| C→S | `{"type":"private","to":"Bob","text":"..."}` |
| S→C | `{"type":"chat","from":"Alice","text":"...","time":"22:52:41"}`；私聊额外带 `"private":true,"to":"Bob"` |
| S→C | `{"type":"system","text":"..."}` / `{"type":"error","text":"..."}` |
| C→S | `{"type":"logout"}` |

服务器对异常输入的处理：非法 JSON、未知 type、空昵称、超长昵称、重复昵称、未登录就发消息、私聊对象不在线，都会回 `error` 而不会断开或崩溃。

---

## 4. 编译与运行

### 用 Qt Creator
1. 打开 `ChatRoom.pro`，选择 Kit：`Desktop Qt 6.11.2 MinGW 64-bit`
2. 构建即可（会自动构建 chatserver 与 chatclient 两个子项目）
3. 先运行 chatserver，再运行多个 chatclient 实例（Qt Creator 里可直接修改“运行配置 → 启动时重复运行”）

### 命令行（本机实测命令）
```powershell
$env:PATH = "D:\Qt\6.11.2\mingw_64\bin;D:\Qt\Tools\mingw1310_64\bin;" + $env:PATH
cd ChatRoom\build
qmake ..\ChatRoom.pro -spec win32-g++ "CONFIG+=release"
mingw32-make -j8
windeployqt --release --compiler-runtime chatserver\release\chatserver.exe
```

### 运行
- 图形界面：直接双击两个 exe，服务器点“启动服务”，客户端填昵称点“连接”。
- 一键演示脚本：`run-demo.ps1`（启动 1 个服务器 + 3 个客户端，自动登录并各发一条消息）。

### 命令行参数（辅助调试，便于录屏和自动化测试）
```
chatserver.exe  --port 8888 --autostart
chatclient.exe  -n Alice -c --auto-reconnect --send "消息内容" [--to Bob] [--quit-after 5000]
    -n/--name   昵称
    -c/--connect  启动后自动连接
    --send      登录成功后自动发送一条消息
    --to        自动消息的接收者（留空=广播）
    --auto-reconnect  断线 2 秒后自动重连
    --quit-after      指定毫秒后退出
```

---

## 5. AI 辅助开发过程记录（问题→提示词→方案→验证→修改）

> 这是本次实验里最典型的一段：AI 给的方案能跑，但在异常场景下会崩，最终靠 gdb 定位并改写架构。

1. **问题**：服务器用 `QTcpServer::incomingConnection` 重写 + `QThreadPool` 处理连接。功能测试（连接、广播、私聊）都通过，但用 `SO_LINGER=0` 让客户端发送 RST 之后，服务器进程直接消失（退出码 `0xC0000005`，访问冲突），而正常 FIN 断开却没事。
2. **提示词**：把连接建立的代码（`incomingConnection` 里 `emit ready(id, this)` + 主线程 `QPointer<ClientSession> session = sessionPtr`）贴给 AI，问“RST 断开时服务器崩溃，可能是什么原因”。
3. **AI 方案**：一开始给的是“加 `QObject::deleteLater()` / 加互斥锁 / 在 `run()` 末尾 `waitForDisconnected`”，试过都不能解决。
4. **自己验证**：用 MinGW 的 gdb 跑 debug 版本，RST 之后拿到栈：
   ```
   #7 QtPrivate::FunctorCall<...ClientSession*>::call
      f=ChatServer::handleSessionReady(unsigned long long, ClientSession*)
   #10 QMetaCallEvent::placeMetaCall(QObject*)
   ```
   崩溃点在 `handleSessionReady`：主线程拿到的是**工作线程传过来的裸指针**，而 RST 时工作线程已经 `run()` 结束、栈上的 `ClientSession` 早已析构，主线程再把它塞进 `QPointer` 就是对已释放内存取引用。FIN 断开时因为队列里的事件通常先被处理，才“看起来没问题”。
5. **自己的修改**：
   - 不再跨线程传任何 `QObject*`。会话的发送端抽象成 `SessionMailbox`（`QMutex` + `QQueue<QByteArray>`，`QSharedPointer` 共享），由**主线程创建**、随 `QRunnable` 交给工作线程；
   - 主线程只保存 `SessionMailboxPtr` 和昵称，彻底消除野指针；
   - 删掉 `ready` 信号，`incomingConnection` 里直接注册会话。
6. **回归验证**：`tests/protocol_test.py` 全部 16 项通过，其中 7.1/7.2 就是 RST 场景；同时截图 `05/06` 验证列表同步、`07/08` 验证服务器宕机提示与重连。

---

## 6. 测试

### 自动化协议测试（无需界面）
```powershell
# 先启动服务器
.\build\chatserver\release\chatserver.exe --port 8888 --autostart
# 另开一个终端
py -3 -X utf8 tests\protocol_test.py 8888
```
结果：**16/16 通过**（`tests/test_result.txt` 是完整输出）。覆盖场景：

| 编号 | 场景 | 结果 |
| --- | --- | --- |
| 1.1–1.4 | 3 个客户端同时在线，用户列表递增 1→2→3，老用户收到更新 | PASS |
| 2.1–2.2 | 广播：3 个客户端都收到且**没有重复** | PASS |
| 3.1–3.3 | 私聊：接收方、发送方收到，第三方收不到 | PASS |
| 4.1 | 重复昵称被拒绝 | PASS |
| 5.1–5.2 | 非法 JSON 被拒绝，且连接继续可用 | PASS |
| 6.1–6.2 | 连续快速发送 50 条：顺序正确、不丢不重 | PASS |
| 7.1–7.2 | 客户端 RST 异常断开：列表同步、服务器不崩溃 | PASS |

### 界面截图（`screenshots/`）

| 文件 | 内容 |
| --- | --- |
| 01-server-3clients.png | 服务器：3 个客户端在线、广播/私聊/登录日志、在线用户列表 |
| 02-client-alice.png | Alice：收到 Bob 广播 + Carol 的私聊，右侧在线用户 3 人 |
| 03-client-bob.png | Bob 的界面 |
| 04-client-carol.png | Carol：显示“【私聊】我 → Alice”和“发送给 Alice” |
| 05-server-after-kill-carol.png | 强制结束 Carol 进程后：日志“用户 Carol 已离开，在线 2 人”，列表只剩 2 人 |
| 06-client-bob-userlist-updated.png | Bob 收到“Carol 离开了聊天室”，在线 2 人 |
| 07-client-server-down.png | 服务器进程被结束后：红字“与服务器的连接已断开”，提示可重连 |
| 08-client-reconnected.png | 服务器重启后自动重连成功，重新登录并刷新用户列表 |
| 09-server-after-restart.png | 重启后的服务器日志（端口释放后可重新监听） |

服务器日志文件在 exe 同目录（`build/chatserver/release/server.log`），副本见 `tests/logs/server.log`，每条都带时间戳，可直接作为报告里的运行证据。

---

## 7. 已知限制

- 协议是明文 JSON，没有加密与鉴权，仅用于实验。
- 昵称是唯一标识，没有账号体系；同名用户会被拒绝登录。
- 线程池线程数上限 48，超过后新连接会短暂排队（实验中 50 个客户端以内无感知）。
- 消息不做持久化，服务器重启后历史消息不保留。
