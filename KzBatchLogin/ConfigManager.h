#pragma once

#include "AccountModel.h"
#include <vector>

class ConfigManager
{
public:
    static CString GetAppDirectory();
    static CString GetDefaultConfigPath();
    static CString GetDefaultAccountsPath();

    static bool LoadAppConfig(AppConfig& outConfig, const CString& iniPath = _T(""));
    static bool SaveAppConfig(const AppConfig& config, const CString& iniPath = _T(""));

    // 工具授权验证配置（[Auth] 段）
    static bool LoadAuthSettings(CString& outServerUrl, CString& outLastAccount, bool& outRemember, const CString& iniPath = _T(""));
    static bool SaveAuthSettings(const CString& serverUrl, const CString& lastAccount, bool remember, const CString& iniPath = _T(""));

    // 账号列表持久化与导入导出（UTF-8 带 BOM CSV/文本格式：启用,账号,密码,角色名,备注）
    static bool LoadAccounts(std::vector<AccountItem>& outAccounts, const CString& filePath = _T(""));
    static bool SaveAccounts(const std::vector<AccountItem>& accounts, const CString& filePath = _T(""));

    // 导入简化格式（支持 账号,密码,角色名[,备注] 或 启用,账号,密码,角色名,备注，兼容逗号/制表符/竖线分隔）
    static bool ImportAccountsFromText(const CString& filePath, std::vector<AccountItem>& inOutAccounts, int& outAddedCount, int& nextId);
    static bool ExportAccountsToText(const CString& filePath, const std::vector<AccountItem>& accounts);

private:
    static CString EscapeCsvField(const CString& field);
    static void ParseDelimitedLine(const CString& line, std::vector<CString>& outFields);
    static bool ReadFileAsUnicodeText(const CString& filePath, CString& outText);
    static bool WriteUnicodeTextAsUtf8(const CString& filePath, const CString& text);
};
