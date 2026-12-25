#include "stdafx.h"
#include "ToolAuthClient.h"
#include <winhttp.h>
#include <vector>
#include <sstream>

#pragma comment(lib, "winhttp.lib")

std::string ToolAuthClient::WideToUtf8(const CString& str)
{
    if (str.IsEmpty())
    {
        return std::string();
    }
    int len = ::WideCharToMultiByte(CP_UTF8, 0, str, str.GetLength(), NULL, 0, NULL, NULL);
    if (len <= 0)
    {
        return std::string();
    }
    std::string out(len, '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, str, str.GetLength(), &out[0], len, NULL, NULL);
    return out;
}

CString ToolAuthClient::Utf8ToWide(const std::string& utf8)
{
    if (utf8.empty())
    {
        return _T("");
    }
    int len = ::MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), NULL, 0);
    if (len <= 0)
    {
        return _T("");
    }
    CString out;
    LPTSTR pBuf = out.GetBuffer(len + 1);
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), pBuf, len);
    pBuf[len] = _T('\0');
    out.ReleaseBuffer(len);
    return out;
}

std::string ToolAuthClient::EscapeJsonString(const std::string& s)
{
    std::string out;
    out.reserve(s.size() + 16);
    for (size_t i = 0; i < s.size(); ++i)
    {
        unsigned char c = static_cast<unsigned char>(s[i]);
        switch (c)
        {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b";  break;
        case '\f': out += "\\f";  break;
        case '\n': out += "\\n";  break;
        case '\r': out += "\\r";  break;
        case '\t': out += "\\t";  break;
        default:
            if (c < 0x20)
            {
                char buf[8];
                sprintf_s(buf, "\\u%04x", c);
                out += buf;
            }
            else
            {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

CString ToolAuthClient::NormalizeBaseUrl(const CString& serverUrl)
{
    CString url = serverUrl;
    url.Trim();
    while (!url.IsEmpty() && url[url.GetLength() - 1] == _T('/'))
    {
        url = url.Left(url.GetLength() - 1);
    }
    if (!url.IsEmpty() &&
        url.Left(7).CompareNoCase(_T("http://")) != 0 &&
        url.Left(8).CompareNoCase(_T("https://")) != 0)
    {
        url = _T("http://") + url;
    }
    return url;
}

CString ToolAuthClient::FormatDuration(__int64 seconds)
{
    if (seconds <= 0)
    {
        return _T("0分钟");
    }

    __int64 days  = seconds / 86400;
    __int64 rem   = seconds % 86400;
    __int64 hours = rem / 3600;
    __int64 mins  = (rem % 3600) / 60;

    CString text;
    if (days > 0)
    {
        CString part;
        part.Format(_T("%I64d天"), days);
        text += part;
    }
    if (hours > 0)
    {
        CString part;
        part.Format(_T("%I64d小时"), hours);
        text += part;
    }
    if (mins > 0 || text.IsEmpty())
    {
        CString part;
        part.Format(_T("%I64d分钟"), mins);
        text += part;
    }
    return text;
}

bool ToolAuthClient::HttpPostJson(
    const CString& fullUrl,
    const std::string& jsonBodyUtf8,
    std::string& outResponseUtf8,
    CString& outErrMsg)
{
    outResponseUtf8.clear();

    URL_COMPONENTS uc;
    ZeroMemory(&uc, sizeof(uc));
    uc.dwStructSize = sizeof(uc);

    wchar_t hostBuf[256] = { 0 };
    wchar_t pathBuf[1024] = { 0 };
    uc.lpszHostName     = hostBuf;
    uc.dwHostNameLength = _countof(hostBuf);
    uc.lpszUrlPath      = pathBuf;
    uc.dwUrlPathLength  = _countof(pathBuf);

    if (!::WinHttpCrackUrl(fullUrl, fullUrl.GetLength(), 0, &uc))
    {
        outErrMsg.Format(_T("验证服务器地址格式无效: %s"), static_cast<LPCTSTR>(fullUrl));
        return false;
    }

    HINTERNET hSession = ::WinHttpOpen(
        L"KzBatchLogin/1.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (hSession == NULL)
    {
        outErrMsg.Format(_T("初始化 WinHTTP 会话失败 (err=%u)"), ::GetLastError());
        return false;
    }

    ::WinHttpSetTimeouts(hSession, 10000, 10000, 10000, 10000);

    HINTERNET hConnect = ::WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
    if (hConnect == NULL)
    {
        DWORD err = ::GetLastError();
        ::WinHttpCloseHandle(hSession);
        outErrMsg.Format(_T("连接验证服务器失败 (err=%u)"), err);
        return false;
    }

    DWORD reqFlags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = ::WinHttpOpenRequest(
        hConnect,
        L"POST",
        pathBuf[0] ? pathBuf : L"/",
        NULL,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        reqFlags);
    if (hRequest == NULL)
    {
        DWORD err = ::GetLastError();
        ::WinHttpCloseHandle(hConnect);
        ::WinHttpCloseHandle(hSession);
        outErrMsg.Format(_T("创建 HTTP 请求失败 (err=%u)"), err);
        return false;
    }

    const wchar_t* headers = L"Content-Type: application/json; charset=utf-8\r\n";
    BOOL sent = ::WinHttpSendRequest(
        hRequest,
        headers,
        static_cast<DWORD>(-1L),
        jsonBodyUtf8.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(jsonBodyUtf8.c_str()),
        static_cast<DWORD>(jsonBodyUtf8.size()),
        static_cast<DWORD>(jsonBodyUtf8.size()),
        0);

    if (!sent)
    {
        DWORD err = ::GetLastError();
        ::WinHttpCloseHandle(hRequest);
        ::WinHttpCloseHandle(hConnect);
        ::WinHttpCloseHandle(hSession);
        outErrMsg.Format(_T("无法连接到验证服务器，请检查网络或 VPS 端口是否放行 (err=%u)"), err);
        return false;
    }

    if (!::WinHttpReceiveResponse(hRequest, NULL))
    {
        DWORD err = ::GetLastError();
        ::WinHttpCloseHandle(hRequest);
        ::WinHttpCloseHandle(hConnect);
        ::WinHttpCloseHandle(hSession);
        outErrMsg.Format(_T("接收验证服务器响应失败 (err=%u)"), err);
        return false;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    ::WinHttpQueryHeaders(
        hRequest,
        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,
        &statusCode,
        &statusSize,
        WINHTTP_NO_HEADER_INDEX);

    while (true)
    {
        DWORD availBytes = 0;
        if (!::WinHttpQueryDataAvailable(hRequest, &availBytes) || availBytes == 0)
        {
            break;
        }
        std::vector<char> chunk(availBytes);
        DWORD readBytes = 0;
        if (!::WinHttpReadData(hRequest, &chunk[0], availBytes, &readBytes) || readBytes == 0)
        {
            break;
        }
        outResponseUtf8.append(&chunk[0], readBytes);
    }

    ::WinHttpCloseHandle(hRequest);
    ::WinHttpCloseHandle(hConnect);
    ::WinHttpCloseHandle(hSession);

    if (statusCode != 200)
    {
        outErrMsg.Format(_T("验证服务器返回 HTTP %u"), statusCode);
        return false;
    }

    return true;
}

static size_t FindJsonKeyValueStart(const std::string& json, const char* key)
{
    std::string pattern = "\"";
    pattern += key;
    pattern += "\"";

    size_t pos = json.find(pattern);
    while (pos != std::string::npos)
    {
        size_t colon = pos + pattern.size();
        while (colon < json.size() && (json[colon] == ' ' || json[colon] == '\t' || json[colon] == '\r' || json[colon] == '\n'))
        {
            ++colon;
        }
        if (colon < json.size() && json[colon] == ':')
        {
            size_t valStart = colon + 1;
            while (valStart < json.size() && (json[valStart] == ' ' || json[valStart] == '\t' || json[valStart] == '\r' || json[valStart] == '\n'))
            {
                ++valStart;
            }
            return valStart;
        }
        pos = json.find(pattern, pos + pattern.size());
    }
    return std::string::npos;
}

bool ToolAuthClient::ParseJsonBool(const std::string& json, const char* key, bool& outVal)
{
    size_t pos = FindJsonKeyValueStart(json, key);
    if (pos == std::string::npos)
    {
        return false;
    }
    if (json.compare(pos, 4, "true") == 0)
    {
        outVal = true;
        return true;
    }
    if (json.compare(pos, 5, "false") == 0)
    {
        outVal = false;
        return true;
    }
    return false;
}

bool ToolAuthClient::ParseJsonInt64(const std::string& json, const char* key, __int64& outVal)
{
    size_t pos = FindJsonKeyValueStart(json, key);
    if (pos == std::string::npos || pos >= json.size())
    {
        return false;
    }
    char* endPtr = NULL;
    __int64 val = _strtoi64(json.c_str() + pos, &endPtr, 10);
    if (endPtr == json.c_str() + pos)
    {
        return false;
    }
    outVal = val;
    return true;
}

bool ToolAuthClient::ParseJsonString(const std::string& json, const char* key, CString& outVal)
{
    outVal.Empty();
    size_t pos = FindJsonKeyValueStart(json, key);
    if (pos == std::string::npos || pos >= json.size() || json[pos] != '"')
    {
        return false;
    }

    ++pos; // skip opening quote
    std::string raw;
    while (pos < json.size())
    {
        char c = json[pos++];
        if (c == '"')
        {
            outVal = Utf8ToWide(raw);
            return true;
        }
        if (c == '\\' && pos < json.size())
        {
            char esc = json[pos++];
            switch (esc)
            {
            case '"':  raw.push_back('"');  break;
            case '\\': raw.push_back('\\'); break;
            case '/':  raw.push_back('/');  break;
            case 'b':  raw.push_back('\b'); break;
            case 'f':  raw.push_back('\f'); break;
            case 'n':  raw.push_back('\n'); break;
            case 'r':  raw.push_back('\r'); break;
            case 't':  raw.push_back('\t'); break;
            default:   raw.push_back(esc);  break;
            }
        }
        else
        {
            raw.push_back(c);
        }
    }
    return false;
}

bool ToolAuthClient::Login(
    const CString& serverUrl,
    const CString& username,
    const CString& password,
    ToolAuthSession& outSession,
    CString& outErrMsg)
{
    outSession = ToolAuthSession();
    CString baseUrl = NormalizeBaseUrl(serverUrl);
    if (baseUrl.IsEmpty())
    {
        outErrMsg = _T("请输入验证服务器地址（例如 http://你的VPS_IP:8765）");
        return false;
    }

    std::ostringstream oss;
    oss << "{\"username\":\"" << EscapeJsonString(WideToUtf8(username))
        << "\",\"password\":\"" << EscapeJsonString(WideToUtf8(password)) << "\"}";

    std::string resp;
    if (!HttpPostJson(baseUrl + _T("/api/login"), oss.str(), resp, outErrMsg))
    {
        return false;
    }

    bool ok = false;
    if (!ParseJsonBool(resp, "ok", ok))
    {
        outErrMsg = _T("验证服务器返回了无法解析的响应数据");
        return false;
    }

    outSession.serverUrl = baseUrl;
    outSession.username  = username;
    ParseJsonString(resp, "code", outSession.code);
    ParseJsonString(resp, "message", outSession.message);
    ParseJsonString(resp, "token", outSession.token);
    ParseJsonString(resp, "first_login_at", outSession.firstLoginAt);
    ParseJsonString(resp, "expire_at", outSession.expireAt);
    ParseJsonString(resp, "server_time", outSession.serverTime);
    ParseJsonInt64(resp, "used_seconds", outSession.usedSeconds);
    ParseJsonInt64(resp, "remaining_seconds", outSession.remainingSeconds);

    if (!ok)
    {
        outErrMsg = outSession.message.IsEmpty() ? _T("账号验证失败") : outSession.message;
        return false;
    }

    outSession.authenticated = true;
    return true;
}

bool ToolAuthClient::Heartbeat(
    const CString& serverUrl,
    const CString& token,
    ToolAuthSession& inOutSession,
    CString& outErrMsg)
{
    CString baseUrl = NormalizeBaseUrl(serverUrl);
    std::ostringstream oss;
    oss << "{\"token\":\"" << EscapeJsonString(WideToUtf8(token)) << "\"}";

    std::string resp;
    if (!HttpPostJson(baseUrl + _T("/api/heartbeat"), oss.str(), resp, outErrMsg))
    {
        // 网络抖动时返回 false 但保留 code 为空，由调用方区分“明确到期/踢下线”与“临时网络异常”
        inOutSession.code = _T("NET_ERROR");
        return false;
    }

    bool ok = false;
    if (!ParseJsonBool(resp, "ok", ok))
    {
        inOutSession.code = _T("PARSE_ERROR");
        outErrMsg = _T("心跳响应格式异常");
        return false;
    }

    ParseJsonString(resp, "code", inOutSession.code);
    ParseJsonString(resp, "message", inOutSession.message);
    ParseJsonString(resp, "expire_at", inOutSession.expireAt);
    ParseJsonString(resp, "server_time", inOutSession.serverTime);
    ParseJsonInt64(resp, "used_seconds", inOutSession.usedSeconds);
    ParseJsonInt64(resp, "remaining_seconds", inOutSession.remainingSeconds);

    if (!ok)
    {
        outErrMsg = inOutSession.message.IsEmpty() ? _T("授权会话已失效或已到期") : inOutSession.message;
        return false;
    }

    return true;
}

void ToolAuthClient::Logout(const CString& serverUrl, const CString& token)
{
    if (serverUrl.IsEmpty() || token.IsEmpty())
    {
        return;
    }
    CString baseUrl = NormalizeBaseUrl(serverUrl);
    std::ostringstream oss;
    oss << "{\"token\":\"" << EscapeJsonString(WideToUtf8(token)) << "\"}";

    std::string resp;
    CString err;
    HttpPostJson(baseUrl + _T("/api/logout"), oss.str(), resp, err);
}
