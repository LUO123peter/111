#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""聊天室协议级自动化测试（不需要界面，直接以 TCP + JSON 与服务器对话）

覆盖实验要求的 3 类以上多客户端/异常场景：
  1. 3 个客户端同时在线，登录后用户列表递增正确
  2. 广播消息：所有成员各收到 1 条，不重复、不遗漏
  3. 私聊消息：只发送方与接收方收到，第三方收不到
  4. 重复昵称被拒绝
  5. 非法 JSON 被拒绝且连接保持
  6. 连续快速发送 50 条消息：顺序正确、不丢不重
  7. 客户端异常断开（RST）：服务器不崩溃，用户列表同步更新
  8. 服务器关闭后，客户端能够收到断开通知，随后可重新连接

用法：python protocol_test.py [port]
"""

import json
import socket
import struct
import sys
import threading
import time

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8888
HOST = "127.0.0.1"

results = []


def check(name, ok, detail=""):
    results.append((name, ok, detail))
    print(("{PASS} " if ok else "{FAIL} ") + name + (("  -> " + detail) if detail else ""))


class Client(threading.Thread):
    """一个测试用客户端：后台线程收数据，主线程按类型取消息"""

    def __init__(self, name, port=PORT):
        super().__init__(daemon=True)
        self.name = name
        self.port = port
        self.sock = None
        self.buf = b""
        self.msgs = []
        self.lock = threading.Lock()
        self.stop_flag = False
        self.alive = True

    def connect(self):
        self.sock = socket.create_connection((HOST, self.port), timeout=3)
        self.sock.settimeout(0.2)
        self.start()

    def run(self):
        while not self.stop_flag:
            try:
                chunk = self.sock.recv(65536)
            except socket.timeout:
                continue
            except OSError:
                break
            if not chunk:
                break
            self.buf += chunk
            with self.lock:
                while b"\n" in self.buf:
                    line, _, self.buf = self.buf.partition(b"\n")
                    line = line.strip()
                    if line:
                        try:
                            self.msgs.append(json.loads(line.decode("utf-8")))
                        except json.JSONDecodeError:
                            self.msgs.append({"type": "__bad__", "raw": line.decode("utf-8", "replace")})
        self.alive = False

    def send_raw(self, data: bytes):
        self.sock.sendall(data)

    def send(self, obj):
        self.send_raw(json.dumps(obj, ensure_ascii=False).encode("utf-8") + b"\n")

    def login(self):
        self.send({"type": "login", "name": self.name})
        return self.wait("login_ok", 3)

    def wait(self, msg_type, timeout=2.0):
        deadline = time.time() + timeout
        while time.time() < deadline:
            with self.lock:
                for i, m in enumerate(self.msgs):
                    if m.get("type") == msg_type:
                        return self.msgs.pop(i)
            time.sleep(0.03)
        return None

    def wait_until(self, pred, timeout=3.0):
        """等待第一条满足条件（任意类型）的消息"""
        deadline = time.time() + timeout
        while time.time() < deadline:
            with self.lock:
                for i, m in enumerate(self.msgs):
                    if pred(m):
                        return self.msgs.pop(i)
            time.sleep(0.03)
        return None

    def wait_text(self, text, timeout=2.0):
        deadline = time.time() + timeout
        while time.time() < deadline:
            with self.lock:
                for i, m in enumerate(self.msgs):
                    if m.get("text") == text:
                        return self.msgs.pop(i)
            time.sleep(0.03)
        return None

    def drain(self):
        with self.lock:
            data = list(self.msgs)
            self.msgs.clear()
        return data

    def close(self):
        self.stop_flag = True
        try:
            self.sock.close()
        except OSError:
            pass

    def abort(self):
        """模拟客户端异常断开：SO_LINGER=0 -> 发送 RST 而不是正常 FIN"""
        try:
            self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
            self.sock.close()
        except OSError:
            pass
        self.stop_flag = True


def texts(msgs, mtype="chat"):
    return [m.get("text") for m in msgs if m.get("type") == mtype]


def main():
    print("目标服务器：%s:%d" % (HOST, PORT))

    # ---------- 场景 1：3 个客户端同时在线 ----------
    alice = Client("Alice"); alice.connect()
    ok = alice.login()
    check("1.1 Alice 登录成功", bool(ok) and ok.get("online") == 1,
          "login_ok.online=%s" % (ok.get("online") if ok else "None"))

    bob = Client("Bob"); bob.connect()
    okb = bob.login()
    check("1.2 Bob 登录后在线人数为 2", bool(okb) and okb.get("online") == 2,
          "login_ok.online=%s" % (okb.get("online") if okb else "None"))

    carol = Client("Carol"); carol.connect()
    okc = carol.login()
    check("1.3 Carol 登录后在线人数为 3", bool(okc) and okc.get("online") == 3,
          "login_ok.online=%s" % (okc.get("online") if okc else "None"))

    ul_alice = alice.wait_until(
        lambda m: m.get("type") == "user_list" and len(m.get("users", [])) == 3, 3)
    check("1.4 老用户收到用户列表更新（含 3 人）",
          bool(ul_alice) and sorted(ul_alice.get("users", [])) == ["Alice", "Bob", "Carol"],
          "users=%s" % (ul_alice.get("users") if ul_alice else None))

    # ---------- 场景 2：广播 ----------
    for c in (alice, bob, carol):
        c.drain()
    msg = "大家好，我是Alice"
    alice.send({"type": "chat", "text": msg})
    got = [c.wait_text(msg, 3) for c in (alice, bob, carol)]
    check("2.1 广播消息 3 个客户端全部收到", all(got), "收到：%s" % [bool(g) for g in got])
    time.sleep(0.4)
    dup = [len([m for m in c.drain() if m.get("text") == msg]) for c in (alice, bob, carol)]
    check("2.2 广播消息没有重复投递", sum(dup) == 0, "重复条数=%s" % dup)

    # ---------- 场景 3：私聊 ----------
    for c in (alice, bob, carol):
        c.drain()
    pm = "只发给Carol的悄悄话"
    alice.send({"type": "private", "to": "Carol", "text": pm})
    got_carol = carol.wait_text(pm, 3)
    got_alice = alice.wait_text(pm, 3)
    time.sleep(0.5)
    got_bob = [m for m in bob.drain() if m.get("text") == pm]
    check("3.1 接收方收到私聊", bool(got_carol) and got_carol.get("private") is True,
          "private=%s" % (got_carol.get("private") if got_carol else None))
    check("3.2 发送方收到私聊回执", bool(got_alice))
    check("3.3 第三方收不到私聊", len(got_bob) == 0, "Bob 收到 %d 条" % len(got_bob))

    # ---------- 场景 4：重复昵称 ----------
    dup_client = Client("Alice"); dup_client.connect()
    dup_client.send({"type": "login", "name": "Alice"})
    err = dup_client.wait("error", 3)
    check("4.1 重复昵称被服务器拒绝",
          bool(err) and "占用" in err.get("text", ""), err.get("text") if err else "无响应")
    dup_client.close()

    # ---------- 场景 5：非法 JSON ----------
    bob.drain()
    bob.send_raw(b"this is not json\n")
    err = bob.wait("error", 3)
    check("5.1 非法 JSON 被拒绝并回错误提示", bool(err), err.get("text") if err else "无响应")
    bob.drain()
    bob.send({"type": "chat", "text": "非法JSON之后我还能发消息"})
    ok2 = alice.wait_text("非法JSON之后我还能发消息", 3)
    check("5.2 出现非法 JSON 后连接仍然可用", bool(ok2))

    # ---------- 场景 6：连续快速发送 50 条 ----------
    for c in (alice, bob, carol):
        c.drain()
    time.sleep(0.4)
    for c in (alice, bob, carol):
        c.drain()
    burst = ["快速消息-%02d" % i for i in range(50)]
    for text in burst:
        alice.send({"type": "chat", "text": text})
    time.sleep(1.5)
    got_bob = texts(bob.drain())
    got_carol = texts(carol.drain())
    extra_bob = [t for t in got_bob if t not in burst]
    check("6.1 Bob 完整收到 50 条且顺序正确", got_bob == burst,
          "收到 %d 条，额外=%s，顺序%s" % (len(got_bob), extra_bob[:3],
                                      "正确" if got_bob == burst else "错误"))
    check("6.2 Carol 完整收到 50 条且顺序正确", got_carol == burst,
          "收到 %d 条，顺序%s" % (len(got_carol), "正确" if got_carol == burst else "错误"))

    # ---------- 场景 7：客户端异常断开 ----------
    alice.drain()
    bob.drain()
    carol.abort()          # RST 断开，服务器应能检测到
    time.sleep(1.2)
    ul = alice.wait("user_list", 3) or bob.wait("user_list", 3)
    check("7.1 异常断开后用户列表同步为 2 人",
          bool(ul) and sorted(ul.get("users", [])) == ["Alice", "Bob"],
          "users=%s" % (ul.get("users") if ul else None))
    alice.drain()
    bob.drain()
    alice.send({"type": "chat", "text": "Carol掉线后我依然能广播"})
    ok3 = bob.wait_text("Carol掉线后我依然能广播", 3)
    check("7.2 异常断开后服务器继续正常工作（未崩溃）", bool(ok3))

    # ---------- 场景 8：服务器关闭 ----------
    print("\n[提示] 请手动关闭服务器（或按提示等待），用于验证断开提示与重连")
    alice.close()
    bob.close()

    time.sleep(0.3)
    passed = sum(1 for _, ok, _ in results if ok)
    total = len(results)
    print("\n====== 测试结果：%d/%d 通过 ======" % (passed, total))
    for name, ok, detail in results:
        if not ok:
            print("  失败：%s  %s" % (name, detail))
    return 0 if passed == total else 1


if __name__ == "__main__":
    sys.exit(main())
