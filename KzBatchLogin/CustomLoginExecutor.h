#pragma once

#include "ILoginExecutor.h"
#include "KzProtocolClient.h"

// ============================================================================
// 《抗战英雄传》真实协议登录执行器
// 直接通过 TCP 原生协议连接 ServerGame，完成：
//   加密握手 -> QueryIDServer -> Login -> QueryAccountChar -> SelectChar -> EnterGame -> 在线心跳保活
// ============================================================================
class CustomLoginExecutor : public ILoginExecutor, public IKzSessionLogCallback
{
public:
    CustomLoginExecutor();
    virtual ~CustomLoginExecutor();

    virtual bool ConnectAndInit(const LoginContext& ctx, int& outLinkId, CString& outErrMsg);
    virtual bool SubmitAccountPassword(const LoginContext& ctx, CString& outErrMsg);
    virtual bool QueryRoles(const LoginContext& ctx, CString& outErrMsg);
    virtual bool SelectRoleAndEnterGame(const LoginContext& ctx, CString& outErrMsg);
    virtual bool KeepOnline(const LoginContext& ctx, CString& outDisconnectReason);
    virtual bool SendCustomCommand(UINT cmdId, const CString& cmdText);
    virtual void Disconnect(const LoginContext& ctx);

    // IKzSessionLogCallback
    virtual void OnProtocolLog(const CString& msg);
    virtual void OnProtocolPacket(UINT cmdId, const CString& summary);

private:
    KzProtocolClient        m_client;
    ILoginProgressCallback* m_pCallback;
    CString                 m_accountName;
};

class ILoginExecutorFactory
{
public:
    virtual ~ILoginExecutorFactory() {}
    virtual ILoginExecutor* Create() = 0;
};

class CustomLoginExecutorFactory : public ILoginExecutorFactory
{
public:
    virtual ILoginExecutor* Create()
    {
        return new CustomLoginExecutor();
    }
};
