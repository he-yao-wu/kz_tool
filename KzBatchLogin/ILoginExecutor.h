#pragma once

#include "AccountModel.h"
#include "RoleWorkflow.h"

class ILoginProgressCallback
{
public:
    virtual ~ILoginProgressCallback() {}
    virtual void OnLog(const CString& message) = 0;
    virtual void OnStageChanged(int accountId, LoginStatus status, int linkId, const CString& serverAddr, const CString& detail) = 0;
    virtual void OnDebugPacket(const CString& account, UINT cmdId, const CString& summary) { UNREFERENCED_PARAMETER(account); UNREFERENCED_PARAMETER(cmdId); UNREFERENCED_PARAMETER(summary); }
};

struct LoginContext
{
    AccountItem             account;
    AppConfig               config;
    RoleWorkflow            workflow;
    volatile LONG*          pGlobalCancel;
    volatile LONG*          pLocalCancel;
    ILoginProgressCallback* pCallback;

    LoginContext()
        : pGlobalCancel(NULL)
        , pLocalCancel(NULL)
        , pCallback(NULL)
    {
    }

    bool IsCancelled() const
    {
        if (pGlobalCancel != NULL && ::InterlockedCompareExchange(const_cast<volatile LONG*>(pGlobalCancel), 0, 0) != 0)
        {
            return true;
        }
        if (pLocalCancel != NULL && ::InterlockedCompareExchange(const_cast<volatile LONG*>(pLocalCancel), 0, 0) != 0)
        {
            return true;
        }
        return false;
    }

    void Log(const CString& msg) const
    {
        if (pCallback != NULL)
        {
            pCallback->OnLog(msg);
        }
    }

    void UpdateStage(LoginStatus status, int linkId, const CString& serverAddr, const CString& detail) const
    {
        if (pCallback != NULL)
        {
            pCallback->OnStageChanged(account.id, status, linkId, serverAddr, detail);
        }
    }
};

inline bool SleepWithCancel(const LoginContext& ctx, int totalMs)
{
    int elapsed = 0;
    while (elapsed < totalMs)
    {
        if (ctx.IsCancelled())
        {
            return false;
        }
        int slice = (totalMs - elapsed > 50) ? 50 : (totalMs - elapsed);
        ::Sleep(slice);
        elapsed += slice;
    }
    return !ctx.IsCancelled();
}

// 登录执行器抽象接口
class ILoginExecutor
{
public:
    virtual ~ILoginExecutor() {}

    // 1. 连接服务器并完成握手 + 获取 LinkID
    virtual bool ConnectAndInit(const LoginContext& ctx, int& outLinkId, CString& outErrMsg) = 0;

    // 2. 提交账号密码认证
    virtual bool SubmitAccountPassword(const LoginContext& ctx, CString& outErrMsg) = 0;

    // 3. 查询账号下角色列表
    virtual bool QueryRoles(const LoginContext& ctx, CString& outErrMsg) = 0;

    // 4. 按角色名选择角色并进入游戏世界
    virtual bool SelectRoleAndEnterGame(const LoginContext& ctx, CString& outErrMsg) = 0;

    // 5. 登录后保持在线（发送心跳、接收服务端消息），直到取消或断线
    virtual bool KeepOnline(const LoginContext& ctx, CString& outDisconnectReason) = 0;

    // 5.5 供内网调试面板/定时调度器向当前在线会话发送单条自定义测试命令
    virtual bool SendCustomCommand(UINT cmdId, const CString& cmdText) { UNREFERENCED_PARAMETER(cmdId); UNREFERENCED_PARAMETER(cmdText); return false; }

    // 5.6 供客户端模式按角色独立触发/停止 Lua 剧本
    virtual bool TriggerRoleAction(const CString& scenarioName, CString& outErrMsg)
    {
        UNREFERENCED_PARAMETER(scenarioName);
        outErrMsg = _T("当前执行器不支持客户端角色剧本下发");
        return false;
    }
    virtual void StopRoleAction() {}
    virtual void UpdateRoleWorkflow(const RoleWorkflow& wf) { UNREFERENCED_PARAMETER(wf); }

    // 6. 断开连接并清理资源
    virtual void Disconnect(const LoginContext& ctx) = 0;
};
