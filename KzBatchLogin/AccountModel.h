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

// 单角色进游戏后的功能状态（统一走客户端 Lua 剧本通道）
enum RoleActionChannel
{
    ROLE_ACTION_NONE       = 0,  // 不执行
    ROLE_ACTION_PLAN_A_LUA = 1   // 客户端内网测试版 Lua 剧本 (WM_COPYDATA)
};

inline CString RoleActionChannelToShortText(int channel)
{
    return (channel == ROLE_ACTION_PLAN_A_LUA) ? _T("Lua剧本") : _T("-");
}

struct AccountItem
{
    int         id;
    bool        enabled;
    CString     account;
    CString     password;
    CString     roleName;
    CString     remark;
    int         actionChannel;  // 角色独立功能通道 (RoleActionChannel)
    CString     actionPlan;     // 剧本名(方案A) 或 宏步骤(方案C)

    // 运行时会话状态（不持久化）
    int         linkId;
    CString     serverAddr;
    LoginStatus status;
    CString     statusMessage;

    AccountItem()
        : id(0)
        , enabled(true)
        , actionChannel(ROLE_ACTION_NONE)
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

// 运行模式：启动真实客户端自动进游戏 / 无头协议直连
enum RunMode
{
    RUN_MODE_CLIENT_GUI = 0,    // 批量启动 ClientGUI_r.exe 并自动选服、输账密、选角进游戏
    RUN_MODE_PROTOCOL   = 1     // 纯协议无客户端直连压测模式
};

// 内置选服服务器地址（仅保存在程序内存中，界面不展示；如需切换内网/外网只需改此常量）
#define DEFAULT_SELECT_SERVER_IP    _T("192.168.101.105")
#define DEFAULT_SELECT_SERVER_PORT  10003

struct AppConfig
{
    int     runMode;            // 运行模式 (RUN_MODE_CLIENT_GUI / RUN_MODE_PROTOCOL)
    CString clientExePath;      // 客户端模式下的 ClientGUI_r.exe 完整路径
    int     clientLoginWaitMs;  // 客户端点击登录后等待选角界面加载时间（毫秒）
    bool    autoRunRoleAction;  // 客户端进游戏后是否自动按角色配置执行功能(方案A/C)

    CString selectServerIp;     // 选服服务器 IP（仅内存保存，界面不展示）
    int     selectServerPort;   // 选服服务器端口 (内部默认 10003，不在界面展示)
    CString gameServerName;     // 目标游戏服务器名称（界面展示用）
    CString gameServerIp;       // 游戏服务器 IP（仅内存保存，用于发包连接）
    int     gameServerPort;     // 游戏服务器端口（仅内存保存，默认 10002）
    CString plateName;          // 平台/渠道名（内部固定为 官方）
    CString clientVersion;      // 可选版本号 (留空则跳过版本检查)

    int     loginIntervalMs;    // 账号之间启动间隔（毫秒）
    int     stepTimeoutMs;      // 单步超时（毫秒）
    int     maxConcurrency;     // 登录阶段最大并发数
    bool    keepOnline;         // 协议模式保持长连接心跳 / 客户端模式托管进程支持一键关闭
    bool    showPassword;       // 列表是否明文显示密码

    AppConfig()
        : runMode(RUN_MODE_CLIENT_GUI)
        , clientExePath(_T(""))
        , clientLoginWaitMs(5000)
        , autoRunRoleAction(true)
        , selectServerIp(DEFAULT_SELECT_SERVER_IP)
        , selectServerPort(DEFAULT_SELECT_SERVER_PORT)
        , gameServerName(_T(""))
        , gameServerIp(_T(""))
        , gameServerPort(10002)
        , plateName(_T("官方"))
        , clientVersion(_T(""))
        , loginIntervalMs(1500)
        , stepTimeoutMs(15000)
        , maxConcurrency(1)
        , keepOnline(true)
        , showPassword(false)
    {
    }
};
