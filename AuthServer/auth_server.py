#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
KzBatchLogin 轻量级账号授权与到期验证服务端 (Python 3 标准库 + SQLite)
零第三方依赖，直接部署到 Google Cloud VPS 即可运行。

用法示例:
  1) 启动服务:
     python3 auth_server.py serve --host 0.0.0.0 --port 8765

  2) 添加账号（首次登录激活，30天有效）:
     python3 auth_server.py add test01 123456 --days 30 --remark "内网测试"

  3) 添加账号（指定绝对到期时间）:
     python3 auth_server.py add test02 123456 --expire "2027-01-31 23:59:59"

  4) 添加账号（限制累计使用时长，如总共可用 120 分钟）:
     python3 auth_server.py add test03 123456 --days 7 --max-minutes 120

  5) 查看所有账号及已使用时长 / 剩余有效期:
     python3 auth_server.py list

  6) 给账号续期 / 改密 / 禁用 / 启用 / 删除:
     python3 auth_server.py renew test01 --days 30
     python3 auth_server.py passwd test01 newpass123
     python3 auth_server.py disable test01
     python3 auth_server.py enable test01
     python3 auth_server.py delete test01
"""

import argparse
import datetime
import hashlib
import hmac
import json
import os
import secrets
import sqlite3
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


DEFAULT_DB_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "auth_users.db")
BEIJING_TZ = datetime.timezone(datetime.timedelta(hours=8))
DB_LOCK = threading.Lock()


def now_ts() -> int:
    return int(time.time())


def format_ts(ts) -> str:
    if ts is None or ts <= 0:
        return ""
    dt = datetime.datetime.fromtimestamp(int(ts), tz=BEIJING_TZ)
    return dt.strftime("%Y-%m-%d %H:%M:%S")


def parse_datetime_str(text: str) -> int:
    text = text.strip()
    for fmt in ("%Y-%m-%d %H:%M:%S", "%Y-%m-%d %H:%M", "%Y-%m-%d"):
        try:
            dt = datetime.datetime.strptime(text, fmt).replace(tzinfo=BEIJING_TZ)
            return int(dt.timestamp())
        except ValueError:
            continue
    raise ValueError("日期格式无效，请使用 YYYY-MM-DD HH:MM:SS 或 YYYY-MM-DD")


def format_duration(seconds: int) -> str:
    if seconds <= 0:
        return "0分钟"
    days, rem = divmod(int(seconds), 86400)
    hours, rem = divmod(rem, 3600)
    minutes = rem // 60
    parts = []
    if days > 0:
        parts.append(f"{days}天")
    if hours > 0:
        parts.append(f"{hours}小时")
    if minutes > 0 or not parts:
        parts.append(f"{minutes}分钟")
    return "".join(parts)


def hash_password(password: str, salt_hex: str = None) -> str:
    if not salt_hex:
        salt_hex = secrets.token_hex(16)
    dk = hashlib.pbkdf2_hmac("sha256", password.encode("utf-8"), bytes.fromhex(salt_hex), 100000)
    return f"{salt_hex}${dk.hex()}"


def verify_password(password: str, stored_hash: str) -> bool:
    if "$" not in stored_hash:
        return False
    salt_hex, expected_hex = stored_hash.split("$", 1)
    try:
        dk = hashlib.pbkdf2_hmac("sha256", password.encode("utf-8"), bytes.fromhex(salt_hex), 100000)
    except ValueError:
        return False
    return hmac.compare_digest(dk.hex(), expected_hex)


class AuthDatabase:
    def __init__(self, db_path: str):
        self.db_path = db_path
        self._init_db()

    def _connect(self) -> sqlite3.Connection:
        conn = sqlite3.connect(self.db_path, timeout=15.0)
        conn.row_factory = sqlite3.Row
        return conn

    def _init_db(self):
        with DB_LOCK:
            conn = self._connect()
            try:
                conn.executescript(
                    """
                    CREATE TABLE IF NOT EXISTS users (
                        id                INTEGER PRIMARY KEY AUTOINCREMENT,
                        username          TEXT NOT NULL UNIQUE,
                        password_hash     TEXT NOT NULL,
                        enabled           INTEGER NOT NULL DEFAULT 1,
                        created_at        INTEGER NOT NULL,
                        valid_seconds     INTEGER NOT NULL DEFAULT 0,
                        first_login_at    INTEGER DEFAULT NULL,
                        expire_at         INTEGER DEFAULT NULL,
                        max_use_seconds   INTEGER NOT NULL DEFAULT 0,
                        used_seconds      INTEGER NOT NULL DEFAULT 0,
                        last_login_at     INTEGER DEFAULT NULL,
                        last_heartbeat_at INTEGER DEFAULT NULL,
                        last_ip           TEXT DEFAULT '',
                        login_count       INTEGER NOT NULL DEFAULT 0,
                        current_token     TEXT DEFAULT '',
                        allow_multi       INTEGER NOT NULL DEFAULT 0,
                        remark            TEXT DEFAULT ''
                    );

                    CREATE TABLE IF NOT EXISTS login_logs (
                        id          INTEGER PRIMARY KEY AUTOINCREMENT,
                        username    TEXT NOT NULL,
                        action      TEXT NOT NULL,
                        client_ip   TEXT DEFAULT '',
                        result      TEXT NOT NULL,
                        detail      TEXT DEFAULT '',
                        created_at  INTEGER NOT NULL
                    );
                    """
                )
                conn.commit()
            finally:
                conn.close()

    def _write_log(self, conn, username: str, action: str, client_ip: str, result: str, detail: str):
        conn.execute(
            "INSERT INTO login_logs (username, action, client_ip, result, detail, created_at) VALUES (?, ?, ?, ?, ?, ?)",
            (username, action, client_ip, result, detail, now_ts()),
        )

    def add_user(self, username: str, password: str, valid_seconds: int = 0, expire_at: int = None,
                 max_use_seconds: int = 0, allow_multi: int = 0, remark: str = ""):
        if not username or not password:
            raise ValueError("账号和密码不能为空")
        if valid_seconds <= 0 and not expire_at and max_use_seconds <= 0:
            raise ValueError("请至少指定 --days / --hours / --expire / --max-minutes 之一")

        pwd_hash = hash_password(password)
        ts = now_ts()
        with DB_LOCK:
            conn = self._connect()
            try:
                conn.execute(
                    """
                    INSERT INTO users
                    (username, password_hash, enabled, created_at, valid_seconds, expire_at,
                     max_use_seconds, allow_multi, remark)
                    VALUES (?, ?, 1, ?, ?, ?, ?, ?, ?)
                    """,
                    (username, pwd_hash, ts, int(valid_seconds), expire_at, int(max_use_seconds), int(allow_multi), remark),
                )
                conn.commit()
            finally:
                conn.close()

    def list_users(self):
        with DB_LOCK:
            conn = self._connect()
            try:
                rows = conn.execute("SELECT * FROM users ORDER BY id ASC").fetchall()
                return [dict(r) for r in rows]
            finally:
                conn.close()

    def renew_user(self, username: str, add_seconds: int = 0, new_expire_at: int = None, add_max_use_seconds: int = 0):
        ts = now_ts()
        with DB_LOCK:
            conn = self._connect()
            try:
                row = conn.execute("SELECT * FROM users WHERE username = ?", (username,)).fetchone()
                if not row:
                    raise ValueError(f"账号不存在: {username}")

                expire_at = row["expire_at"]
                valid_seconds = row["valid_seconds"]
                max_use_seconds = row["max_use_seconds"]

                if new_expire_at is not None:
                    expire_at = int(new_expire_at)
                elif add_seconds > 0:
                    if expire_at is not None:
                        base = max(int(expire_at), ts)
                        expire_at = base + int(add_seconds)
                    else:
                        valid_seconds = int(valid_seconds) + int(add_seconds)

                if add_max_use_seconds > 0:
                    max_use_seconds = int(max_use_seconds) + int(add_max_use_seconds)

                conn.execute(
                    "UPDATE users SET expire_at = ?, valid_seconds = ?, max_use_seconds = ? WHERE username = ?",
                    (expire_at, valid_seconds, max_use_seconds, username),
                )
                conn.commit()
            finally:
                conn.close()

    def set_enabled(self, username: str, enabled: bool):
        with DB_LOCK:
            conn = self._connect()
            try:
                cur = conn.execute(
                    "UPDATE users SET enabled = ?, current_token = CASE WHEN ? = 0 THEN '' ELSE current_token END WHERE username = ?",
                    (1 if enabled else 0, 1 if enabled else 0, username),
                )
                if cur.rowcount == 0:
                    raise ValueError(f"账号不存在: {username}")
                conn.commit()
            finally:
                conn.close()

    def set_password(self, username: str, new_password: str):
        pwd_hash = hash_password(new_password)
        with DB_LOCK:
            conn = self._connect()
            try:
                cur = conn.execute(
                    "UPDATE users SET password_hash = ?, current_token = '' WHERE username = ?",
                    (pwd_hash, username),
                )
                if cur.rowcount == 0:
                    raise ValueError(f"账号不存在: {username}")
                conn.commit()
            finally:
                conn.close()

    def delete_user(self, username: str):
        with DB_LOCK:
            conn = self._connect()
            try:
                cur = conn.execute("DELETE FROM users WHERE username = ?", (username,))
                if cur.rowcount == 0:
                    raise ValueError(f"账号不存在: {username}")
                conn.commit()
            finally:
                conn.close()

    def _compute_remaining(self, row, ts: int):
        """
        返回 (is_expired: bool, remaining_seconds: int, reason: str, expire_at: int)
        同时支持：到期时间戳 (expire_at) 与 累计使用时长上限 (max_use_seconds)
        """
        expire_at = row["expire_at"]
        used_seconds = int(row["used_seconds"] or 0)
        max_use_seconds = int(row["max_use_seconds"] or 0)

        rem_candidates = []
        if expire_at is not None and int(expire_at) > 0:
            rem_time = int(expire_at) - ts
            if rem_time <= 0:
                return True, 0, f"账号已于 {format_ts(expire_at)} 到期，无法继续使用", int(expire_at)
            rem_candidates.append(rem_time)

        if max_use_seconds > 0:
            rem_use = max_use_seconds - used_seconds
            if rem_use <= 0:
                return True, 0, f"累计使用时长已达上限（已用 {format_duration(used_seconds)}），无法继续使用", int(expire_at or 0)
            rem_candidates.append(rem_use)

        remaining = min(rem_candidates) if rem_candidates else 0
        return False, remaining, "", int(expire_at or 0)

    def authenticate(self, username: str, password: str, client_ip: str) -> dict:
        ts = now_ts()
        with DB_LOCK:
            conn = self._connect()
            try:
                row = conn.execute("SELECT * FROM users WHERE username = ?", (username,)).fetchone()
                if not row:
                    self._write_log(conn, username, "login", client_ip, "fail", "账号不存在")
                    conn.commit()
                    return {"ok": False, "code": "NOT_FOUND", "message": "账号或密码错误"}

                if not verify_password(password, row["password_hash"]):
                    self._write_log(conn, username, "login", client_ip, "fail", "密码错误")
                    conn.commit()
                    return {"ok": False, "code": "BAD_PASSWORD", "message": "账号或密码错误"}

                if int(row["enabled"]) == 0:
                    self._write_log(conn, username, "login", client_ip, "fail", "账号已被禁用")
                    conn.commit()
                    return {"ok": False, "code": "DISABLED", "message": "该账号已被管理员禁用"}

                # 首次登录激活计时：若尚未激活且配置了 valid_seconds，则从首次登录时间开始算到期时间
                first_login_at = row["first_login_at"]
                expire_at = row["expire_at"]
                if first_login_at is None:
                    first_login_at = ts
                    if expire_at is None and int(row["valid_seconds"] or 0) > 0:
                        expire_at = ts + int(row["valid_seconds"])
                    conn.execute(
                        "UPDATE users SET first_login_at = ?, expire_at = ? WHERE id = ?",
                        (first_login_at, expire_at, row["id"]),
                    )
                    row = conn.execute("SELECT * FROM users WHERE id = ?", (row["id"],)).fetchone()

                is_expired, remaining, reason, final_expire_at = self._compute_remaining(row, ts)
                if is_expired:
                    self._write_log(conn, username, "login", client_ip, "expired", reason)
                    conn.commit()
                    return {
                        "ok": False,
                        "code": "EXPIRED",
                        "message": reason,
                        "first_login_at": format_ts(first_login_at),
                        "expire_at": format_ts(final_expire_at),
                        "used_seconds": int(row["used_seconds"] or 0),
                        "remaining_seconds": 0,
                        "server_time": format_ts(ts),
                    }

                token = secrets.token_hex(32)
                conn.execute(
                    """
                    UPDATE users
                    SET last_login_at = ?, last_heartbeat_at = ?, last_ip = ?,
                        login_count = login_count + 1, current_token = ?
                    WHERE id = ?
                    """,
                    (ts, ts, client_ip, token, row["id"]),
                )
                self._write_log(conn, username, "login", client_ip, "ok", f"剩余 {format_duration(remaining)}")
                conn.commit()

                elapsed_since_first = max(0, ts - int(first_login_at))
                return {
                    "ok": True,
                    "code": "OK",
                    "message": "登录验证通过",
                    "token": token,
                    "username": username,
                    "first_login_at": format_ts(first_login_at),
                    "expire_at": format_ts(final_expire_at),
                    "used_seconds": int(row["used_seconds"] or 0),
                    "elapsed_since_first": elapsed_since_first,
                    "remaining_seconds": int(remaining),
                    "server_time": format_ts(ts),
                }
            finally:
                conn.close()

    def heartbeat(self, token: str, client_ip: str, is_logout: bool = False) -> dict:
        ts = now_ts()
        if not token:
            return {"ok": False, "code": "INVALID_TOKEN", "message": "无效会话令牌"}

        with DB_LOCK:
            conn = self._connect()
            try:
                row = conn.execute("SELECT * FROM users WHERE current_token = ?", (token,)).fetchone()
                if not row:
                    return {"ok": False, "code": "KICKED", "message": "登录状态已失效（账号已在其他地方登录或被强制下线）"}

                if int(row["enabled"]) == 0:
                    conn.execute("UPDATE users SET current_token = '' WHERE id = ?", (row["id"],))
                    conn.commit()
                    return {"ok": False, "code": "DISABLED", "message": "该账号已被管理员禁用"}

                # 按服务端实际经过的秒数累加使用时长（单次心跳上限保护 300s，防休眠异常）
                last_hb = int(row["last_heartbeat_at"] or ts)
                delta = max(0, min(ts - last_hb, 300))
                new_used = int(row["used_seconds"] or 0) + delta

                if is_logout:
                    conn.execute(
                        "UPDATE users SET used_seconds = ?, last_heartbeat_at = ?, current_token = '' WHERE id = ?",
                        (new_used, ts, row["id"]),
                    )
                    self._write_log(conn, row["username"], "logout", client_ip, "ok", f"累计使用 {format_duration(new_used)}")
                    conn.commit()
                    return {"ok": True, "code": "OK", "message": "已安全退出", "used_seconds": new_used}

                conn.execute(
                    "UPDATE users SET used_seconds = ?, last_heartbeat_at = ?, last_ip = ? WHERE id = ?",
                    (new_used, ts, client_ip, row["id"]),
                )
                row = conn.execute("SELECT * FROM users WHERE id = ?", (row["id"],)).fetchone()

                is_expired, remaining, reason, final_expire_at = self._compute_remaining(row, ts)
                if is_expired:
                    conn.execute("UPDATE users SET current_token = '' WHERE id = ?", (row["id"],))
                    self._write_log(conn, row["username"], "heartbeat", client_ip, "expired", reason)
                    conn.commit()
                    return {
                        "ok": False,
                        "code": "EXPIRED",
                        "message": reason,
                        "expire_at": format_ts(final_expire_at),
                        "used_seconds": new_used,
                        "remaining_seconds": 0,
                        "server_time": format_ts(ts),
                    }

                conn.commit()
                return {
                    "ok": True,
                    "code": "OK",
                    "message": "会话有效",
                    "expire_at": format_ts(final_expire_at),
                    "used_seconds": new_used,
                    "remaining_seconds": int(remaining),
                    "server_time": format_ts(ts),
                }
            finally:
                conn.close()


class AuthRequestHandler(BaseHTTPRequestHandler):
    db: AuthDatabase = None

    def log_message(self, format_str, *args):
        ts = format_ts(now_ts())
        sys.stdout.write(f"[{ts}] {self.address_string()} - {format_str % args}\n")
        sys.stdout.flush()

    def _send_json(self, status_code: int, payload: dict):
        body = json.dumps(payload, ensure_ascii=False).encode("utf-8")
        self.send_response(status_code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def _read_json_body(self) -> dict:
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            return {}
        if length <= 0 or length > 65536:
            return {}
        raw = self.rfile.read(length)
        try:
            return json.loads(raw.decode("utf-8"))
        except Exception:
            return {}

    def _get_client_ip(self) -> str:
        forwarded = self.headers.get("X-Forwarded-For", "")
        if forwarded:
            return forwarded.split(",")[0].strip()
        return self.client_address[0]

    def do_GET(self):
        if self.path == "/api/health":
            self._send_json(200, {"ok": True, "server_time": format_ts(now_ts())})
            return
        self._send_json(404, {"ok": False, "message": "Not Found"})

    def do_POST(self):
        client_ip = self._get_client_ip()
        data = self._read_json_body()

        if self.path == "/api/login":
            username = str(data.get("username", "")).strip()
            password = str(data.get("password", ""))
            if not username or not password:
                self._send_json(200, {"ok": False, "code": "INVALID_PARAM", "message": "请输入账号和密码"})
                return
            res = self.db.authenticate(username, password, client_ip)
            self._send_json(200, res)
            return

        if self.path == "/api/heartbeat":
            token = str(data.get("token", "")).strip()
            res = self.db.heartbeat(token, client_ip, is_logout=False)
            self._send_json(200, res)
            return

        if self.path == "/api/logout":
            token = str(data.get("token", "")).strip()
            res = self.db.heartbeat(token, client_ip, is_logout=True)
            self._send_json(200, res)
            return

        self._send_json(404, {"ok": False, "message": "Not Found"})


def cmd_serve(args):
    db = AuthDatabase(args.db)
    AuthRequestHandler.db = db
    server = ThreadingHTTPServer((args.host, args.port), AuthRequestHandler)
    print(f"授权验证服务已启动: http://{args.host}:{args.port}")
    print(f"SQLite 数据库文件: {args.db}")
    print("接口列表: GET /api/health, POST /api/login, POST /api/heartbeat, POST /api/logout")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\n正在关闭服务...")
        server.server_close()


def cmd_add(args):
    db = AuthDatabase(args.db)
    valid_seconds = int(args.days * 86400 + args.hours * 3600 + args.minutes * 60)
    expire_at = parse_datetime_str(args.expire) if args.expire else None
    max_use_seconds = int(args.max_minutes * 60)
    db.add_user(
        username=args.username,
        password=args.password,
        valid_seconds=valid_seconds,
        expire_at=expire_at,
        max_use_seconds=max_use_seconds,
        remark=args.remark or "",
    )
    print(f"[成功] 已添加账号: {args.username}")
    if expire_at:
        print(f"       固定到期时间: {format_ts(expire_at)}")
    if valid_seconds > 0:
        print(f"       首次登录激活有效期: {format_duration(valid_seconds)}")
    if max_use_seconds > 0:
        print(f"       累计使用时长上限: {format_duration(max_use_seconds)}")


def cmd_list(args):
    db = AuthDatabase(args.db)
    users = db.list_users()
    ts = now_ts()
    if not users:
        print("(暂无账号记录)")
        return

    header = f"{'ID':<4} {'账号':<16} {'状态':<6} {'首次登录':<20} {'到期时间':<20} {'已用时长':<12} {'剩余有效':<12} {'备注'}"
    print(header)
    print("-" * 110)
    for u in users:
        status = "启用" if u["enabled"] else "禁用"
        first_str = format_ts(u["first_login_at"]) or "未激活"
        expire_str = format_ts(u["expire_at"]) or (f"激活+{format_duration(u['valid_seconds'])}" if u["valid_seconds"] else "-")
        used_str = format_duration(u["used_seconds"] or 0)
        if u["first_login_at"] is None and not u["expire_at"]:
            rem_str = "待激活"
        else:
            is_exp, rem, _, _ = db._compute_remaining(u, ts)
            rem_str = "已到期" if is_exp else format_duration(rem)
        print(f"{u['id']:<4} {u['username']:<16} {status:<6} {first_str:<20} {expire_str:<20} {used_str:<12} {rem_str:<12} {u['remark']}")


def cmd_renew(args):
    db = AuthDatabase(args.db)
    add_seconds = int(args.days * 86400 + args.hours * 3600)
    new_expire = parse_datetime_str(args.expire) if args.expire else None
    add_max_use = int(args.add_max_minutes * 60)
    db.renew_user(args.username, add_seconds=add_seconds, new_expire_at=new_expire, add_max_use_seconds=add_max_use)
    print(f"[成功] 已为账号 {args.username} 续期")


def cmd_toggle(args, enabled: bool):
    db = AuthDatabase(args.db)
    db.set_enabled(args.username, enabled)
    print(f"[成功] 账号 {args.username} 已{'启用' if enabled else '禁用'}")


def cmd_passwd(args):
    db = AuthDatabase(args.db)
    db.set_password(args.username, args.password)
    print(f"[成功] 已修改账号 {args.username} 的密码（原会话已失效）")


def cmd_delete(args):
    db = AuthDatabase(args.db)
    db.delete_user(args.username)
    print(f"[成功] 已删除账号 {args.username}")


def main():
    parser = argparse.ArgumentParser(description="KzBatchLogin 授权验证服务端与账号管理工具")
    parser.add_argument("--db", default=DEFAULT_DB_PATH, help="SQLite 数据库路径")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_serve = sub.add_parser("serve", help="启动 HTTP 授权验证服务")
    p_serve.add_argument("--host", default="0.0.0.0", help="监听地址 (默认 0.0.0.0)")
    p_serve.add_argument("--port", type=int, default=8765, help="监听端口 (默认 8765)")
    p_serve.set_defaults(func=cmd_serve)

    p_add = sub.add_parser("add", help="添加授权账号")
    p_add.add_argument("username", help="账号名")
    p_add.add_argument("password", help="密码")
    p_add.add_argument("--days", type=float, default=0, help="首次登录激活有效天数")
    p_add.add_argument("--hours", type=float, default=0, help="首次登录激活有效小时数")
    p_add.add_argument("--minutes", type=float, default=0, help="首次登录激活有效分钟数")
    p_add.add_argument("--expire", default="", help="固定到期时间，例如 '2027-01-31 23:59:59'")
    p_add.add_argument("--max-minutes", type=float, default=0, help="可选：累计在线使用时长上限（分钟）")
    p_add.add_argument("--remark", default="", help="备注")
    p_add.set_defaults(func=cmd_add)

    p_list = sub.add_parser("list", help="列出所有账号与到期状态")
    p_list.set_defaults(func=cmd_list)

    p_renew = sub.add_parser("renew", help="给已有账号续期")
    p_renew.add_argument("username", help="账号名")
    p_renew.add_argument("--days", type=float, default=0, help="增加有效天数")
    p_renew.add_argument("--hours", type=float, default=0, help="增加有效小时数")
    p_renew.add_argument("--expire", default="", help="直接设置新的到期时间")
    p_renew.add_argument("--add-max-minutes", type=float, default=0, help="增加累计使用分钟上限")
    p_renew.set_defaults(func=cmd_renew)

    p_disable = sub.add_parser("disable", help="禁用账号")
    p_disable.add_argument("username", help="账号名")
    p_disable.set_defaults(func=lambda a: cmd_toggle(a, False))

    p_enable = sub.add_parser("enable", help="启用账号")
    p_enable.add_argument("username", help="账号名")
    p_enable.set_defaults(func=lambda a: cmd_toggle(a, True))

    p_passwd = sub.add_parser("passwd", help="重置账号密码")
    p_passwd.add_argument("username", help="账号名")
    p_passwd.add_argument("password", help="新密码")
    p_passwd.set_defaults(func=cmd_passwd)

    p_del = sub.add_parser("delete", help="删除账号")
    p_del.add_argument("username", help="账号名")
    p_del.set_defaults(func=cmd_delete)

    args = parser.parse_args()
    try:
        args.func(args)
    except Exception as exc:
        print(f"[错误] {exc}", file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
