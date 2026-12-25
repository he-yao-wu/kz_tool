#include "stdafx.h"
#include "CustomLoginExecutor.h"

CustomLoginExecutor::CustomLoginExecutor()
    : m_pCallback(NULL)
{
}

CustomLoginExecutor::~CustomLoginExecutor()
{
    m_client.SetLogCallback(NULL);
    m_client.Close();
}

bool CustomLoginExecutor::ConnectAndInit(const LoginContext& ctx, int& outLinkId, CString& outErrMsg)
{
    outLinkId     = 0;
    m_pCallback   = ctx.pCallback;
    m_accountName = ctx.account.account;
    m_client.SetLogCallback(this);

    CString serverLabel = ctx.config.gameServerName.IsEmpty() ? _T("目标服务器") : ctx.config.gameServerName;
    CString logMsg;
    logMsg.Format(_T("[%s] 正在连接服务器 [%s] 并进行密钥握手..."),
        static_cast<LPCTSTR>(ctx.account.account),
        static_cast<LPCTSTR>(serverLabel));
    ctx.Log(logMsg);

    if (!m_client.ConnectAndHandshake(
            ctx.config.gameServerIp,
            ctx.config.gameServerPort,
            ctx.config.stepTimeoutMs,
            ctx.pGlobalCancel,
            ctx.pLocalCancel,
            outErrMsg))
    {
        return false;
    }

    if (!m_client.QueryId(
            ctx.config.stepTimeoutMs,
            ctx.pGlobalCancel,
            ctx.pLocalCancel,
            outLinkId,
            outErrMsg))
    {
        return false;
    }

    logMsg.Format(_T("[%s] 密钥握手成功，服务端分配 LinkID=%d"),
        static_cast<LPCTSTR>(ctx.account.account),
        outLinkId);
    ctx.Log(logMsg);

    // 适当留出极短缓冲，与官方客户端 Net.lua 节奏一致
    if (!SleepWithCancel(ctx, 200))
    {
        outErrMsg = _T("用户取消");
        return false;
    }

    return true;
}

bool CustomLoginExecutor::SubmitAccountPassword(const LoginContext& ctx, CString& outErrMsg)
{
    CString logMsg;
    logMsg.Format(_T("[%s] 正在提交账号密码登录..."),
        static_cast<LPCTSTR>(ctx.account.account));
    ctx.Log(logMsg);

    if (!m_client.LoginAccount(
            ctx.account.account,
            ctx.account.password,
            ctx.config.plateName,
            ctx.config.stepTimeoutMs,
            ctx.pGlobalCancel,
            ctx.pLocalCancel,
            outErrMsg))
    {
        return false;
    }

    logMsg.Format(_T("[%s] 账号认证通过。"), static_cast<LPCTSTR>(ctx.account.account));
    ctx.Log(logMsg);
    return true;
}

bool CustomLoginExecutor::QueryRoles(const LoginContext& ctx, CString& outErrMsg)
{
    std::vector<CString> roles;
    if (!m_client.QueryAccountChars(
            ctx.config.stepTimeoutMs,
            ctx.pGlobalCancel,
            ctx.pLocalCancel,
            roles,
            outErrMsg))
    {
        return false;
    }

    CString roleListStr;
    bool foundTarget = false;
    for (size_t i = 0; i < roles.size(); ++i)
    {
        if (i > 0)
        {
            roleListStr += _T(", ");
        }
        roleListStr += roles[i];
        if (roles[i] == ctx.account.roleName)
        {
            foundTarget = true;
        }
    }

    CString logMsg;
    logMsg.Format(_T("[%s] 账号角色列表(%u个)：%s"),
        static_cast<LPCTSTR>(ctx.account.account),
        static_cast<unsigned int>(roles.size()),
        static_cast<LPCTSTR>(roleListStr.IsEmpty() ? _T("无") : roleListStr));
    ctx.Log(logMsg);

    if (!roles.empty() && !foundTarget)
    {
        outErrMsg.Format(_T("账号下未找到角色 \"%s\"（可用角色：%s）"),
            static_cast<LPCTSTR>(ctx.account.roleName),
            static_cast<LPCTSTR>(roleListStr));
        return false;
    }

    return true;
}

bool CustomLoginExecutor::SelectRoleAndEnterGame(const LoginContext& ctx, CString& outErrMsg)
{
    CString logMsg;
    logMsg.Format(_T("[%s] 正在选择角色 \"%s\" 并进入游戏世界..."),
        static_cast<LPCTSTR>(ctx.account.account),
        static_cast<LPCTSTR>(ctx.account.roleName));
    ctx.Log(logMsg);

    if (!m_client.SelectRole(
            ctx.account.roleName,
            ctx.config.clientVersion,
            ctx.config.stepTimeoutMs,
            ctx.pGlobalCancel,
            ctx.pLocalCancel,
            outErrMsg))
    {
        return false;
    }

    if (!m_client.EnterGame(
            ctx.config.stepTimeoutMs,
            ctx.pGlobalCancel,
            ctx.pLocalCancel,
            outErrMsg))
    {
        return false;
    }

    logMsg.Format(_T("[%s] 角色 \"%s\" 已成功进入游戏世界！(LinkID=%d)"),
        static_cast<LPCTSTR>(ctx.account.account),
        static_cast<LPCTSTR>(ctx.account.roleName),
        m_client.GetLinkId());
    ctx.Log(logMsg);
    return true;
}

bool CustomLoginExecutor::KeepOnline(const LoginContext& ctx, CString& outDisconnectReason)
{
    return m_client.KeepOnlineLoop(ctx.pGlobalCancel, ctx.pLocalCancel, outDisconnectReason);
}

bool CustomLoginExecutor::SendCustomCommand(UINT cmdId, const CString& cmdText)
{
    return m_client.SendCustomCommand(cmdId, cmdText);
}

void CustomLoginExecutor::Disconnect(const LoginContext& ctx)
{
    UNREFERENCED_PARAMETER(ctx);
    m_client.SetLogCallback(NULL);
    m_client.Close();
}

void CustomLoginExecutor::OnProtocolLog(const CString& msg)
{
    if (m_pCallback != NULL)
    {
        m_pCallback->OnLog(msg);
    }
}

void CustomLoginExecutor::OnProtocolPacket(UINT cmdId, const CString& summary)
{
    if (m_pCallback != NULL)
    {
        m_pCallback->OnDebugPacket(m_accountName, cmdId, summary);
    }
}
