# Google Cloud VPS 轻量授权验证服务部署与运维指南

`auth_server.py` 仅使用 **Python 3 标准库 + 内置 SQLite**，无需安装 MySQL、Nginx 或任何 `pip` 第三方包，单文件即可运行。

- **VPS 部署目录**：`/home`
- **服务脚本路径**：`/home/auth_server.py`
- **数据库路径**：`/home/auth_users.db`（首次运行自动创建）
- **服务地址**：`http://35.212.252.12:8765`

---

## 1. 下载或更新服务端脚本

从私密 Gist 直接拉取到 `/home/auth_server.py`：

```bash
cd /home
curl -fsSL "https://gist.github.com/he-yao-wu/f0ff9c1aa1908e198bf1cc51ef85b92a/raw/f4ed47e2f890ca7a0192f7526601fb1a954e1936/auth_server.py" -o /home/auth_server.py
chmod +x /home/auth_server.py
python3 -c "import sqlite3; print('OK:', sqlite3.sqlite_version)"
```

---

## 2. 放行 Google Cloud 防火墙端口

1. 在 Google Cloud Console -> **VPC 网络 -> 防火墙** 中添加入站规则，放行 TCP 端口 `8765`。
2. 若 VPS 系统内启用了 `ufw`：
   ```bash
   sudo ufw allow 8765/tcp
   ```

---

## 3. 配置 `systemd` 后台常驻服务（开机自启）

```bash
sudo tee /etc/systemd/system/kz-auth.service > /dev/null << 'EOF'
[Unit]
Description=KzBatchLogin Auth Server
After=network.target

[Service]
Type=simple
WorkingDirectory=/home
ExecStart=/usr/bin/python3 /home/auth_server.py serve --host 0.0.0.0 --port 8765
Restart=always
RestartSec=3

[Install]
WantedBy=multi-user.target
EOF

systemctl daemon-reload
systemctl enable --now kz-auth
systemctl status kz-auth --no-pager
```

测试接口连通性：
```bash
curl http://35.212.252.12:8765/api/health
```

常用后台服务管理命令：
```bash
# 查看实时登录/心跳日志（按 Ctrl+C 退出查看，不会停止服务）
journalctl -u kz-auth -f

# 重启 / 停止 / 查看状态
systemctl restart kz-auth
systemctl stop kz-auth
systemctl status kz-auth --no-pager
```

---

## 4. 常用账号管理命令（直接生效，无需重启服务）

```bash
# 1) 添加账号（首次登录激活，30天有效）
python3 /home/auth_server.py add zhangsan 123456 --days 30 --remark "张三"

# 2) 添加账号（固定到期日期）
python3 /home/auth_server.py add zhangsan 123456 --expire "2026-12-21 17:59:59"

# 3) 添加账号（7天有效 + 累计在线时长上限 180 分钟）
python3 /home/auth_server.py add temp01 123456 --days 7 --max-minutes 180

# 4) 添加短期测试账号（例如 2 分钟有效）
python3 /home/auth_server.py add test2m 123456 --minutes 2

# 5) 查看所有账号的首次登录时间、已用时长、到期时间与剩余时间
python3 /home/auth_server.py list

# 6) 续期 30 天
python3 /home/auth_server.py renew zhangsan --days 30

# 7) 直接修改到期时间为指定时间
python3 /home/auth_server.py renew zhangsan --expire "2026-12-24 18:00:00"

# 8) 修改为 5 分钟后失效（按北京时间自动计算）
python3 /home/auth_server.py renew zhangsan --expire "$(TZ=Asia/Shanghai date -d '+5 minutes' '+%Y-%m-%d %H:%M:%S')"

# 9) 禁用 / 启用 / 改密 / 删除
python3 /home/auth_server.py disable zhangsan
python3 /home/auth_server.py enable zhangsan
python3 /home/auth_server.py passwd zhangsan NewPass123
python3 /home/auth_server.py delete zhangsan
```

> **安全建议**：如果后续想升级为 HTTPS，可在 VPS 上前置 Caddy / Nginx 反向代理到 `127.0.0.1:8765`，客户端 `WinHTTP` 原生同时支持 `http://` 和 `https://`。
