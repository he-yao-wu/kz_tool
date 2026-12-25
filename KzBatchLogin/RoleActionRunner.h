#pragma once

#include "AccountModel.h"

// 客户端内网测试版 WM_COPYDATA 桥接约定常量
#define KZ_QA_COPYDATA_MAGIC    0x4B5A5141UL   // 'KZQA'
#define KZ_QA_COPYDATA_ACK      0x51414F4BUL   // 'QAOK'

class IRoleActionCallback
{
public:
    virtual ~IRoleActionCallback() {}
    virtual void OnActionLog(const CString& msg) = 0;
    virtual void OnActionStatus(const CString& statusText) = 0;
};

// ============================================================================
// 单角色客户端 Lua 剧本下发器（WM_COPYDATA 通道）
// ============================================================================
class RoleActionRunner
{
public:
    RoleActionRunner();
    ~RoleActionRunner();

    // 向指定角色客户端窗口下发 Lua 剧本指令（如 hangmu_idle / boss_nanjing / huoyan_task）
    bool StartAction(
        HWND hGameWnd,
        const CString& roleLabel,
        const CString& scenarioName,
        IRoleActionCallback* pCallback,
        CString& outErrMsg);

    // 通知指定角色客户端停止当前正在运行的 Lua 剧本
    void StopAction(HWND hGameWnd, const CString& roleLabel, IRoleActionCallback* pCallback);

    // 底层单条 WM_COPYDATA 投递（RUN|<脚本路径>|<剧本名> / STOP）
    static bool SendClientCommand(HWND hGameWnd, const CString& commandText, CString& outErrMsg);

    // 定位工具目录下的 qa_runner.lua（不污染游戏客户端目录）
    static CString ResolveQaScriptPath();

private:
    bool m_hasActiveScenario;
};
