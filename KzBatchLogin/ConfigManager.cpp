#include "stdafx.h"
#include "ConfigManager.h"
#include "ToolAuthClient.h"

CString ConfigManager::GetAppDirectory()
{
    TCHAR szPath[MAX_PATH] = { 0 };
    DWORD len = ::GetModuleFileName(NULL, szPath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH)
    {
        return _T(".");
    }
    CString path(szPath);
    int pos = path.ReverseFind(_T('\\'));
    if (pos != -1)
    {
        path = path.Left(pos);
    }
    return path;
}

CString ConfigManager::GetDefaultConfigPath()
{
    return GetAppDirectory() + _T("\\config.ini");
}

CString ConfigManager::GetDefaultAccountsPath()
{
    return GetAppDirectory() + _T("\\accounts.csv");
}

bool ConfigManager::LoadAppConfig(AppConfig& outConfig, const CString& iniPath)
{
    CString path = iniPath.IsEmpty() ? GetDefaultConfigPath() : iniPath;

    TCHAR buf[512] = { 0 };
    // 运行模式与游戏客户端路径配置
    int mode = ::GetPrivateProfileInt(_T("Client"), _T("RunMode"), RUN_MODE_CLIENT_GUI, path);
    outConfig.runMode = (mode == RUN_MODE_PROTOCOL) ? RUN_MODE_PROTOCOL : RUN_MODE_CLIENT_GUI;

    ::GetPrivateProfileString(_T("Client"), _T("ExePath"), _T(""), buf, _countof(buf), path);
    outConfig.clientExePath = buf;

    outConfig.clientLoginWaitMs = ::GetPrivateProfileInt(_T("Client"), _T("LoginWaitMs"), 5000, path);
    if (outConfig.clientLoginWaitMs < 2000)
    {
        outConfig.clientLoginWaitMs = 2000;
    }

    outConfig.autoRunRoleAction = (::GetPrivateProfileInt(_T("Client"), _T("AutoRunRoleAction"), 1, path) != 0);

    // 选服 IP 与端口固定使用程序内置常量，不暴露在界面也不依赖外部配置文件
    outConfig.selectServerIp   = DEFAULT_SELECT_SERVER_IP;
    outConfig.selectServerPort = DEFAULT_SELECT_SERVER_PORT;

    ::GetPrivateProfileString(_T("Server"), _T("GameServerName"), _T(""), buf, _countof(buf), path);
    outConfig.gameServerName = buf;

    outConfig.gameServerIp.Empty();
    outConfig.gameServerPort = 10002;
    outConfig.plateName      = _T("官方");

    ::GetPrivateProfileString(_T("Server"), _T("ClientVersion"), _T(""), buf, _countof(buf), path);
    outConfig.clientVersion = buf;

    outConfig.loginIntervalMs = ::GetPrivateProfileInt(_T("General"), _T("LoginIntervalMs"), 1500, path);
    if (outConfig.loginIntervalMs < 0)
    {
        outConfig.loginIntervalMs = 0;
    }

    outConfig.stepTimeoutMs = ::GetPrivateProfileInt(_T("General"), _T("StepTimeoutMs"), 15000, path);
    if (outConfig.stepTimeoutMs < 1000)
    {
        outConfig.stepTimeoutMs = 1000;
    }

    // 固定按顺序逐个轮转登录
    outConfig.maxConcurrency = 1;

    outConfig.keepOnline   = (::GetPrivateProfileInt(_T("General"), _T("KeepOnline"), 1, path) != 0);
    outConfig.showPassword = (::GetPrivateProfileInt(_T("General"), _T("ShowPassword"), 0, path) != 0);
    return true;
}

bool ConfigManager::SaveAppConfig(const AppConfig& config, const CString& iniPath)
{
    CString path = iniPath.IsEmpty() ? GetDefaultConfigPath() : iniPath;
    CString strVal;

    strVal.Format(_T("%d"), config.runMode);
    ::WritePrivateProfileString(_T("Client"), _T("RunMode"), strVal, path);
    ::WritePrivateProfileString(_T("Client"), _T("ExePath"), config.clientExePath, path);
    strVal.Format(_T("%d"), config.clientLoginWaitMs);
    ::WritePrivateProfileString(_T("Client"), _T("LoginWaitMs"), strVal, path);
    strVal.Format(_T("%d"), config.autoRunRoleAction ? 1 : 0);
    ::WritePrivateProfileString(_T("Client"), _T("AutoRunRoleAction"), strVal, path);

    ::WritePrivateProfileString(_T("Server"), _T("GameServerName"), config.gameServerName, path);

    // 清理旧版本遗留在 config.ini 中的废弃键（IP/端口/渠道/并发/验证地址均已改为程序内部维护）
    ::WritePrivateProfileString(_T("Server"), _T("SelectServerIp"), NULL, path);
    ::WritePrivateProfileString(_T("Server"), _T("SelectServerPort"), NULL, path);
    ::WritePrivateProfileString(_T("Server"), _T("GameServerIp"), NULL, path);
    ::WritePrivateProfileString(_T("Server"), _T("GameServerPort"), NULL, path);
    ::WritePrivateProfileString(_T("Server"), _T("PlateName"), NULL, path);
    ::WritePrivateProfileString(_T("Server"), _T("ClientVersion"), NULL, path);
    ::WritePrivateProfileString(_T("General"), _T("MaxConcurrency"), NULL, path);
    ::WritePrivateProfileString(_T("General"), _T("WindowTitleKeyword"), NULL, path);
    ::WritePrivateProfileString(_T("General"), _T("WindowClassName"), NULL, path);
    ::WritePrivateProfileString(_T("Auth"), _T("ServerUrl"), NULL, path);

    strVal.Format(_T("%d"), config.loginIntervalMs);
    ::WritePrivateProfileString(_T("General"), _T("LoginIntervalMs"), strVal, path);

    strVal.Format(_T("%d"), config.stepTimeoutMs);
    ::WritePrivateProfileString(_T("General"), _T("StepTimeoutMs"), strVal, path);

    strVal.Format(_T("%d"), config.keepOnline ? 1 : 0);
    ::WritePrivateProfileString(_T("General"), _T("KeepOnline"), strVal, path);

    strVal.Format(_T("%d"), config.showPassword ? 1 : 0);
    ::WritePrivateProfileString(_T("General"), _T("ShowPassword"), strVal, path);

    return true;
}

bool ConfigManager::LoadAuthSettings(CString& outServerUrl, CString& outLastAccount, bool& outRemember, const CString& iniPath)
{
    CString path = iniPath.IsEmpty() ? GetDefaultConfigPath() : iniPath;
    TCHAR buf[512] = { 0 };

    ::GetPrivateProfileString(_T("Auth"), _T("ServerUrl"), DEFAULT_AUTH_SERVER_URL, buf, _countof(buf), path);
    outServerUrl = buf;

    ::GetPrivateProfileString(_T("Auth"), _T("LastAccount"), _T(""), buf, _countof(buf), path);
    outLastAccount = buf;

    outRemember = (::GetPrivateProfileInt(_T("Auth"), _T("Remember"), 1, path) != 0);
    return true;
}

bool ConfigManager::SaveAuthSettings(const CString& serverUrl, const CString& lastAccount, bool remember, const CString& iniPath)
{
    UNREFERENCED_PARAMETER(serverUrl);
    CString path = iniPath.IsEmpty() ? GetDefaultConfigPath() : iniPath;
    ::WritePrivateProfileString(_T("Auth"), _T("ServerUrl"), NULL, path);
    ::WritePrivateProfileString(_T("Auth"), _T("LastAccount"), remember ? lastAccount : _T(""), path);
    ::WritePrivateProfileString(_T("Auth"), _T("Remember"), remember ? _T("1") : _T("0"), path);
    return true;
}

CString ConfigManager::EscapeCsvField(const CString& field)
{
    bool needQuote = (field.Find(_T(',')) != -1 || field.Find(_T('"')) != -1 ||
                      field.Find(_T('\r')) != -1 || field.Find(_T('\n')) != -1);
    if (!needQuote)
    {
        return field;
    }

    CString escaped = field;
    escaped.Replace(_T("\""), _T("\"\""));
    return _T("\"") + escaped + _T("\"");
}

void ConfigManager::ParseDelimitedLine(const CString& line, std::vector<CString>& outFields)
{
    outFields.clear();
    if (line.IsEmpty())
    {
        return;
    }

    TCHAR delimiter = _T(',');
    if (line.Find(_T(',')) == -1)
    {
        if (line.Find(_T('\t')) != -1)
        {
            delimiter = _T('\t');
        }
        else if (line.Find(_T('|')) != -1)
        {
            delimiter = _T('|');
        }
    }

    CString current;
    bool inQuotes = false;
    int len = line.GetLength();
    for (int i = 0; i < len; ++i)
    {
        TCHAR ch = line[i];
        if (ch == _T('"'))
        {
            if (inQuotes && i + 1 < len && line[i + 1] == _T('"'))
            {
                current += _T('"');
                ++i;
            }
            else
            {
                inQuotes = !inQuotes;
            }
        }
        else if (ch == delimiter && !inQuotes)
        {
            outFields.push_back(current);
            current.Empty();
        }
        else
        {
            current += ch;
        }
    }
    outFields.push_back(current);
}

bool ConfigManager::ReadFileAsUnicodeText(const CString& filePath, CString& outText)
{
    outText.Empty();

    HANDLE hFile = ::CreateFile(filePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    DWORD fileSize = ::GetFileSize(hFile, NULL);
    if (fileSize == INVALID_FILE_SIZE || fileSize == 0)
    {
        ::CloseHandle(hFile);
        return (fileSize == 0);
    }

    std::vector<BYTE> buffer(fileSize + 2, 0);
    DWORD bytesRead = 0;
    BOOL ok = ::ReadFile(hFile, &buffer[0], fileSize, &bytesRead, NULL);
    ::CloseHandle(hFile);

    if (!ok || bytesRead == 0)
    {
        return false;
    }

    if (bytesRead >= 2 && buffer[0] == 0xFF && buffer[1] == 0xFE)
    {
        const wchar_t* pWide = reinterpret_cast<const wchar_t*>(&buffer[2]);
        int wcharCount = static_cast<int>((bytesRead - 2) / sizeof(wchar_t));
        outText = CString(pWide, wcharCount);
        return true;
    }

    int offset = 0;
    UINT codePage = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    if (bytesRead >= 3 && buffer[0] == 0xEF && buffer[1] == 0xBB && buffer[2] == 0xBF)
    {
        offset = 3;
        flags = 0;
    }

    const char* pAnsi = reinterpret_cast<const char*>(&buffer[offset]);
    int byteCount = static_cast<int>(bytesRead) - offset;

    int needed = ::MultiByteToWideChar(codePage, flags, pAnsi, byteCount, NULL, 0);
    if (needed == 0 && offset == 0)
    {
        codePage = CP_ACP;
        flags = 0;
        needed = ::MultiByteToWideChar(codePage, flags, pAnsi, byteCount, NULL, 0);
    }

    if (needed > 0)
    {
        LPTSTR pDest = outText.GetBuffer(needed + 1);
        ::MultiByteToWideChar(codePage, flags, pAnsi, byteCount, pDest, needed);
        pDest[needed] = _T('\0');
        outText.ReleaseBuffer(needed);
    }

    return true;
}

bool ConfigManager::WriteUnicodeTextAsUtf8(const CString& filePath, const CString& text)
{
    HANDLE hFile = ::CreateFile(filePath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    const BYTE bom[3] = { 0xEF, 0xBB, 0xBF };
    DWORD written = 0;
    ::WriteFile(hFile, bom, sizeof(bom), &written, NULL);

    if (!text.IsEmpty())
    {
        int utf8Len = ::WideCharToMultiByte(CP_UTF8, 0, text, text.GetLength(), NULL, 0, NULL, NULL);
        if (utf8Len > 0)
        {
            std::vector<char> utf8Buf(utf8Len);
            ::WideCharToMultiByte(CP_UTF8, 0, text, text.GetLength(), &utf8Buf[0], utf8Len, NULL, NULL);
            ::WriteFile(hFile, &utf8Buf[0], static_cast<DWORD>(utf8Len), &written, NULL);
        }
    }

    ::CloseHandle(hFile);
    return true;
}

bool ConfigManager::LoadAccounts(std::vector<AccountItem>& outAccounts, const CString& filePath)
{
    outAccounts.clear();
    CString path = filePath.IsEmpty() ? GetDefaultAccountsPath() : filePath;

    int addedCount = 0;
    int nextId = 1;
    return ImportAccountsFromText(path, outAccounts, addedCount, nextId);
}

bool ConfigManager::SaveAccounts(const std::vector<AccountItem>& accounts, const CString& filePath)
{
    CString path = filePath.IsEmpty() ? GetDefaultAccountsPath() : filePath;
    return ExportAccountsToText(path, accounts);
}

bool ConfigManager::ImportAccountsFromText(const CString& filePath, std::vector<AccountItem>& inOutAccounts, int& outAddedCount, int& nextId)
{
    outAddedCount = 0;

    CString content;
    if (!ReadFileAsUnicodeText(filePath, content))
    {
        return false;
    }

    int start = 0;
    int totalLen = content.GetLength();
    bool isFirstLine = true;

    while (start < totalLen)
    {
        int lineEnd = content.Find(_T('\n'), start);
        if (lineEnd == -1)
        {
            lineEnd = totalLen;
        }

        CString line = content.Mid(start, lineEnd - start);
        start = lineEnd + 1;

        line.Trim(_T("\r\n "));
        if (line.IsEmpty() || line[0] == _T('#') || line[0] == _T(';'))
        {
            continue;
        }

        std::vector<CString> fields;
        ParseDelimitedLine(line, fields);

        if (isFirstLine && !fields.empty())
        {
            isFirstLine = false;
            CString first = fields[0];
            first.Trim();
            if (first.CompareNoCase(_T("启用")) == 0 ||
                first.CompareNoCase(_T("enabled")) == 0 ||
                first.CompareNoCase(_T("账号")) == 0 ||
                first.CompareNoCase(_T("account")) == 0)
            {
                continue;
            }
        }
        else
        {
            isFirstLine = false;
        }

        if (fields.size() < 3)
        {
            continue;
        }

        AccountItem item;
        item.id = nextId++;

        CString col0 = fields[0];
        col0.Trim();
        bool hasEnabledCol = (fields.size() >= 4 && (col0 == _T("0") || col0 == _T("1")));

        if (hasEnabledCol)
        {
            item.enabled  = (col0 != _T("0"));
            item.account  = fields[1];
            item.password = fields[2];
            item.roleName = fields[3];
            if (fields.size() >= 5)
            {
                item.remark = fields[4];
            }
            if (fields.size() >= 6)
            {
                int ch = _ttoi(fields[5]);
                if (ch == ROLE_ACTION_NONE || ch == ROLE_ACTION_PLAN_A_LUA)
                {
                    item.actionChannel = ch;
                }
            }
            if (fields.size() >= 7)
            {
                item.actionPlan = fields[6];
            }
        }
        else
        {
            item.enabled  = true;
            item.account  = fields[0];
            item.password = fields[1];
            item.roleName = fields[2];
            if (fields.size() >= 4)
            {
                item.remark = fields[3];
            }
        }

        item.account.Trim();
        item.password.Trim();
        item.roleName.Trim();
        item.remark.Trim();
        item.actionPlan.Trim();

        if (item.account.IsEmpty())
        {
            continue;
        }

        inOutAccounts.push_back(item);
        ++outAddedCount;
    }

    return true;
}

bool ConfigManager::ExportAccountsToText(const CString& filePath, const std::vector<AccountItem>& accounts)
{
    CString text = _T("启用,账号,密码,角色名,备注,执行方案,功能配置\r\n");
    for (size_t i = 0; i < accounts.size(); ++i)
    {
        const AccountItem& item = accounts[i];
        CString line;
        line.Format(_T("%d,%s,%s,%s,%s,%d,%s\r\n"),
            item.enabled ? 1 : 0,
            static_cast<LPCTSTR>(EscapeCsvField(item.account)),
            static_cast<LPCTSTR>(EscapeCsvField(item.password)),
            static_cast<LPCTSTR>(EscapeCsvField(item.roleName)),
            static_cast<LPCTSTR>(EscapeCsvField(item.remark)),
            item.actionChannel,
            static_cast<LPCTSTR>(EscapeCsvField(item.actionPlan)));
        text += line;
    }

    return WriteUnicodeTextAsUtf8(filePath, text);
}
