#include "stdafx.h"
#include "RoleActionRunner.h"
#include "KzProtocolClient.h"
#include "ConfigManager.h"

RoleActionRunner::RoleActionRunner()
    : m_hasActiveScenario(false)
{
}

RoleActionRunner::~RoleActionRunner()
{
}

CString RoleActionRunner::ResolveQaScriptPath()
{
    CString appDir = ConfigManager::GetAppDirectory();
    const CString candidates[] = {
        appDir + _T("\\qa_runner.lua"),
        appDir + _T("\\ClientQaPlugin\\qa_runner.lua"),
        appDir + _T("\\..\\ClientQaPlugin\\qa_runner.lua"),
        appDir + _T("\\..\\..\\ClientQaPlugin\\qa_runner.lua")
    };

    for (size_t i = 0; i < _countof(candidates); ++i)
    {
        TCHAR fullBuf[MAX_PATH] = { 0 };
        DWORD len = ::GetFullPathName(candidates[i], MAX_PATH, fullBuf, NULL);
        if (len > 0 && len < MAX_PATH)
        {
            DWORD attr = ::GetFileAttributes(fullBuf);
            if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0)
            {
                return CString(fullBuf);
            }
        }
    }

    return _T("");
}

bool RoleActionRunner::SendClientCommand(HWND hGameWnd, const CString& commandText, CString& outErrMsg)
{
    if (hGameWnd == NULL || !::IsWindow(hGameWnd))
    {
        outErrMsg = _T("目标游戏客户端窗口无效或已关闭");
        return false;
    }

    std::string payloadGbk = KzProtocolClient::WideToGbk(commandText);
    COPYDATASTRUCT cds;
    cds.dwData = KZ_QA_COPYDATA_MAGIC;
    cds.cbData = static_cast<DWORD>(payloadGbk.size() + 1);
    cds.lpData = const_cast<char*>(payloadGbk.c_str());

    DWORD_PTR dwResult = 0;
    LRESULT sendOk = ::SendMessageTimeout(
        hGameWnd,
        WM_COPYDATA,
        0,
        reinterpret_cast<LPARAM>(&cds),
        SMTO_ABORTIFHUNG | SMTO_NORMAL,
        2500,
        &dwResult);

    if (sendOk == 0)
    {
        DWORD err = ::GetLastError();
        outErrMsg.Format(_T("WM_COPYDATA 发送超时或失败（错误码=%lu）"), static_cast<unsigned long>(err));
        return false;
    }

    if (dwResult != KZ_QA_COPYDATA_ACK)
    {
        outErrMsg = _T("客户端未响应剧本指令（请确认内网测试版客户端已合入最新 cWindow.cpp 和 CreateGUIView.cpp 并重新编译）");
        return false;
    }

    return true;
}

bool RoleActionRunner::StartAction(
    HWND hGameWnd,
    const CString& roleLabel,
    const CString& scenarioName,
    IRoleActionCallback* pCallback,
    CString& outErrMsg)
{
    CString trimmed = scenarioName;
    trimmed.Trim();

    if (trimmed.IsEmpty())
    {
        outErrMsg = _T("剧本名称不能为空");
        return false;
    }

    if (hGameWnd == NULL || !::IsWindow(hGameWnd))
    {
        outErrMsg = _T("该角色尚未绑定有效的游戏客户端窗口");
        return false;
    }

    CString cmd;
    if (trimmed.CompareNoCase(_T("stop")) == 0)
    {
        cmd = _T("STOP");
    }
    else
    {
        // 自动定位工具目录下的 qa_runner.lua，把绝对路径通过 WM_COPYDATA 传给客户端加载
        CString scriptPath = ResolveQaScriptPath();
        if (scriptPath.IsEmpty())
        {
            outErrMsg.Format(_T("未在工具目录找到 qa_runner.lua，请将其放到程序同目录：%s\\qa_runner.lua"),
                static_cast<LPCTSTR>(ConfigManager::GetAppDirectory()));
            return false;
        }

        CString body = trimmed;
        if (body.Left(6).CompareNoCase(_T("START|")) == 0)
        {
            body = body.Mid(6);
        }
        cmd.Format(_T("RUN|%s|%s"), static_cast<LPCTSTR>(scriptPath), static_cast<LPCTSTR>(body));
    }

    if (!SendClientCommand(hGameWnd, cmd, outErrMsg))
    {
        if (pCallback != NULL)
        {
            CString logMsg;
            logMsg.Format(_T("[%s] 下发剧本失败：%s"),
                static_cast<LPCTSTR>(roleLabel), static_cast<LPCTSTR>(outErrMsg));
            pCallback->OnActionLog(logMsg);
        }
        return false;
    }

    m_hasActiveScenario = (cmd != _T("STOP"));

    if (pCallback != NULL)
    {
        CString logMsg;
        logMsg.Format(_T("[%s] 已下发客户端剧本：%s"),
            static_cast<LPCTSTR>(roleLabel), static_cast<LPCTSTR>(trimmed));
        pCallback->OnActionLog(logMsg);
        pCallback->OnActionStatus(_T("运行剧本:") + trimmed);
    }
    return true;
}

void RoleActionRunner::StopAction(HWND hGameWnd, const CString& roleLabel, IRoleActionCallback* pCallback)
{
    if (m_hasActiveScenario && hGameWnd != NULL && ::IsWindow(hGameWnd))
    {
        CString err;
        SendClientCommand(hGameWnd, _T("STOP"), err);
    }
    m_hasActiveScenario = false;

    if (pCallback != NULL)
    {
        CString logMsg;
        logMsg.Format(_T("[%s] 已停止角色剧本"), static_cast<LPCTSTR>(roleLabel));
        pCallback->OnActionLog(logMsg);
    }
}
