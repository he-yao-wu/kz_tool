#pragma once

#include <afxstr.h>
#include <vector>

enum LoginStatus
{
    LOGIN_STATUS_IDLE = 0,
    LOGIN_STATUS_CONNECTING,
    LOGIN_STATUS_LOGGING_IN,
    LOGIN_STATUS_SELECTING_ROLE,
    LOGIN_STATUS_ONLINE,
    LOGIN_STATUS_SUCCESS,
    LOGIN_STATUS_OFFLINE,
    LOGIN_STATUS_FAILED,
    LOGIN_STATUS_CANCELLED
};

inline CString LoginStatusToText(LoginStatus status)
{
    switch (status)
    {
    case LOGIN_STATUS_IDLE:           return _T("待登录");
    case LOGIN_STATUS_CONNECTING:     return _T("连接握手中");
    case LOGIN_STATUS_LOGGING_IN:     return _T("账号验证中");
    case LOGIN_STATUS_SELECTING_ROLE: return _T("选角进服中");
    case LOGIN_STATUS_ONLINE:         return _T("在线中");
    case LOGIN_STATUS_SUCCESS:        return _T("登录成功");
    case LOGIN_STATUS_OFFLINE:        return _T("已下线");
    case LOGIN_STATUS_FAILED:         return _T("登录失败");
    case LOGIN_STATUS_CANCELLED:      return _T("已取消");
    default:                          return _T("未知");
    }
}

struct AccountItem
{
    int         id;
    bool        enabled;
    CString     account;
    CString     password;
    CString     roleName;
    CString     remark;

    // 运行时会话状态（不持久化）
    int         linkId;
    CString     serverAddr;
    LoginStatus status;
    CString     statusMessage;

    AccountItem()
        : id(0)
        , enabled(true)
        , linkId(0)
        , status(LOGIN_STATUS_IDLE)
    {
    }
};

struct GameWindowInfo
{
    HWND    hwnd;
    DWORD   pid;
    CString title;
    CString className;
    bool    assigned;

    GameWindowInfo()
        : hwnd(NULL)
        , pid(0)
        , assigned(false)
    {
    }
};

struct AppConfig
{
    CString selectServerIp;     // 选服服务器 IP (默认 192.168.101.105)
    int     selectServerPort;   // 选服服务器端口 (默认 10003)
    CString gameServerIp;       // 游戏服务器 IP (默认 192.168.101.105)
    int     gameServerPort;     // 游戏服务器端口 (默认 10002)
    CString plateName;          // 平台/渠道名 (默认 官方)
    CString clientVersion;      // 可选版本号 (留空则跳过版本检查)

    int     loginIntervalMs;    // 账号之间启动间隔（毫秒）
    int     stepTimeoutMs;      // 单步超时（毫秒）
    int     maxConcurrency;     // 登录阶段最大并发数
    bool    keepOnline;         // 登录成功后是否保持长连接在线（定时心跳）
    bool    showPassword;       // 列表是否明文显示密码

    AppConfig()
        : selectServerIp(_T("192.168.101.105"))
        , selectServerPort(10003)
        , gameServerIp(_T("192.168.101.105"))
        , gameServerPort(10002)
        , plateName(_T("官方"))
        , clientVersion(_T(""))
        , loginIntervalMs(1500)
        , stepTimeoutMs(15000)
        , maxConcurrency(2)
        , keepOnline(true)
        , showPassword(false)
    {
    }
};
