#pragma once

#include <afxstr.h>
#include <string>

// 发给同事前，把这里改成您的 Google VPS 授权服务地址（例如 http://34.x.x.x:8765），
// 这样同事打开程序直接输入您给的账号和密码即可登录，无需手动填写服务器地址。
#define DEFAULT_AUTH_SERVER_URL _T("http://35.212.252.12:8765")

// 工具授权登录会话信息（由 VPS 服务端验证返回）
struct ToolAuthSession
{
    bool    authenticated;
    CString serverUrl;
    CString username;
    CString token;
    CString code;
    CString message;
    CString firstLoginAt;
    CString expireAt;
    CString serverTime;
    __int64 usedSeconds;
    __int64 remainingSeconds;

    ToolAuthSession()
        : authenticated(false)
        , usedSeconds(0)
        , remainingSeconds(0)
    {
    }
};

// ============================================================================
// 基于 Windows 原生 WinHTTP 的工具授权客户端（支持 http:// 与 https://）
// 对接 VPS 上的 auth_server.py (/api/login, /api/heartbeat, /api/logout)
// ============================================================================
class ToolAuthClient
{
public:
    // 账号密码登录验证（并校验有效期 / 到期时间 / 累计使用时长）
    static bool Login(
        const CString& serverUrl,
        const CString& username,
        const CString& password,
        ToolAuthSession& outSession,
        CString& outErrMsg);

    // 定时心跳校验（同步累加使用时长，并检测是否中途到期、被禁用或被顶下线）
    static bool Heartbeat(
        const CString& serverUrl,
        const CString& token,
        ToolAuthSession& inOutSession,
        CString& outErrMsg);

    // 退出工具时通知服务端结算最后一次使用时长并注销令牌
    static void Logout(
        const CString& serverUrl,
        const CString& token);

    // 将秒数格式化为友好中文时长（如 "29天12小时30分钟"）
    static CString FormatDuration(__int64 seconds);

private:
    static bool HttpPostJson(
        const CString& fullUrl,
        const std::string& jsonBodyUtf8,
        std::string& outResponseUtf8,
        CString& outErrMsg);

    static std::string WideToUtf8(const CString& str);
    static CString     Utf8ToWide(const std::string& utf8);
    static std::string EscapeJsonString(const std::string& s);

    static bool ParseJsonBool(const std::string& json, const char* key, bool& outVal);
    static bool ParseJsonInt64(const std::string& json, const char* key, __int64& outVal);
    static bool ParseJsonString(const std::string& json, const char* key, CString& outVal);
    static CString NormalizeBaseUrl(const CString& serverUrl);
};
