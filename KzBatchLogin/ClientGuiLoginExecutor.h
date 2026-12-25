#pragma once

#include "ILoginExecutor.h"
#include "RoleActionRunner.h"

// ============================================================================
// 真实游戏客户端 (ClientGUI_r.exe) 批量启动与自动登录执行器
// 严格对齐 D:\Frame 源码：
//   - ClientGUI.cpp: autoupdateparam 读取与多开信号量 (最多 50 开)
//   - cWindow.cpp: 窗口类 "DxFirst"、WM_CLOSE(wParam=1) 优雅退出
//   - CreateGUIView.cpp / WindowsKeyToCEGUIKey.cpp: Win32 消息直通 CEGUI 注入
//   - ServerSelectWindow.xml / ServerSelectWin.lua: 选服与账号登录坐标、窗口标题联动
//   - SelectRoleWindow2.xml / SelectRoleWindow2.lua: 选角槽位/翻页/进入游戏坐标
// ============================================================================
class ClientGuiLoginExecutor : public ILoginExecutor, public IRoleActionCallback
{
public:
    ClientGuiLoginExecutor();
    virtual ~ClientGuiLoginExecutor();

    virtual bool ConnectAndInit(const LoginContext& ctx, int& outLinkId, CString& outErrMsg);
    virtual bool SubmitAccountPassword(const LoginContext& ctx, CString& outErrMsg);
    virtual bool QueryRoles(const LoginContext& ctx, CString& outErrMsg);
    virtual bool SelectRoleAndEnterGame(const LoginContext& ctx, CString& outErrMsg);
    virtual bool KeepOnline(const LoginContext& ctx, CString& outDisconnectReason);
    virtual bool TriggerRoleAction(const CString& scenarioName, CString& outErrMsg);
    virtual void StopRoleAction();
    virtual void UpdateRoleWorkflow(const RoleWorkflow& wf);
    virtual void Disconnect(const LoginContext& ctx);

    // IRoleActionCallback
    virtual void OnActionLog(const CString& msg);
    virtual void OnActionStatus(const CString& statusText);

private:
    // 读取 client_config\clientgui.ini 中的 autoupdateparam，避免启动时跳转到 autoupdate.exe
    static CString ReadAutoUpdateParam(const CString& clientDir);

    // 解析角色名对应的 0-based 角色槽位（支持直接填 "1".."8" 或协议预查询精确匹配角色名）
    bool ResolveRoleSlotIndex(const LoginContext& ctx, int& outSlotIndex, CString& outErrMsg);

    // 按进程 PID 查找游戏主窗口（窗口类 DxFirst）
    static HWND FindMainWindowByPid(DWORD pid);
    static BOOL CALLBACK EnumPidWindowProc(HWND hwnd, LPARAM lParam);

    // 获取当前窗口标题
    static CString GetWindowTitleText(HWND hwnd);

    // 获取客户端窗口客户区宽高
    static bool GetClientSize(HWND hwnd, int& outW, int& outH);

    // 校验游戏进程是否存活
    bool IsProcessAlive() const;

    // 向目标窗口发送 CEGUI 可直接识别的 Win32 鼠标点击/按键/文本消息（无需抢占前台焦点）
    static void PostClientClick(HWND hwnd, int x, int y);
    static void PostVirtualKey(HWND hwnd, UINT vk);
    static void ClearCeguiEditbox(HWND hwnd, int x, int y);
    static void PostGbkText(HWND hwnd, const CString& text);

    // 等待选服登录界面就绪，并按配置服务器名选中目标服务器
    bool WaitServerSelectReadyAndPick(const LoginContext& ctx, CString& outErrMsg);

    // 本角色独立的日常/定时流程轮询（每 1 秒检查一次）
    void PollRoleWorkflowTick(bool isInitialStart);

private:
    HANDLE                  m_hProcess;
    DWORD                   m_dwProcessId;
    HWND                    m_hGameWnd;
    int                     m_resolvedRoleSlot;
    CString                 m_resolvedRoleName;
    bool                    m_closeClientOnDisconnect;

    // 角色独立功能执行（方案A / 方案C）与日程流程状态机
    RoleActionRunner        m_actionRunner;
    ILoginProgressCallback* m_pProgressCallback;
    int                     m_accountId;
    CString                 m_roleLabel;
    CString                 m_serverLabel;

    CRITICAL_SECTION        m_wfCs;
    RoleWorkflow            m_workflow;
    bool                    m_autoWorkflowOn;
    bool                    m_inTimedNode;
    CString                 m_activeNodeTitle;
    DWORD                   m_activeNodeEndTick;
    bool                    m_activeNodeReturnDefault;
    std::map<int, CString>  m_nodeLastTriggeredDate;
};
