#pragma once

#include "AccountModel.h"
#include "RoleWorkflow.h"
#include "ILoginExecutor.h"
#include "CustomLoginExecutor.h"
#include <vector>

#define WM_APP_ITEM_STATUS      (WM_APP + 101)
#define WM_APP_LOG_MESSAGE      (WM_APP + 102)
#define WM_APP_BATCH_FINISHED   (WM_APP + 103)
#define WM_APP_STATS_UPDATE     (WM_APP + 104)
#define WM_APP_DEBUG_PACKET     (WM_APP + 105)

struct OnlineAccountBrief
{
    int     accountId;
    CString displayLabel;
};

struct ItemStatusNotify
{
    int         accountId;
    LoginStatus status;
    int         linkId;
    CString     serverAddr;
    CString     detail;
};

struct BatchStatsNotify
{
    int totalCount;
    int onlineCount;
    int successCount;
    int failedCount;
    int offlineCount;
};

class BatchLoginScheduler : public ILoginProgressCallback
{
public:
    BatchLoginScheduler();
    virtual ~BatchLoginScheduler();

    void SetNotifyHwnd(HWND hWnd);
    void SetMonitorHwnd(HWND hWnd);
    void SetExecutorFactory(ILoginExecutorFactory* pFactory);

    bool IsRunning() const;

    // 查询当前在线的账号列表（供调试与定时调度面板选择）
    void GetOnlineAccounts(std::vector<OnlineAccountBrief>& outOnline);

    // 向指定在线账号（targetAccountId == 0 表示全部在线账号）发送单条自定义调试命令
    bool SendDebugCommand(int targetAccountId, UINT cmdId, const CString& cmdText, int& outSentCount, CString& outErrMsg);

    // 向指定在线客户端角色（targetAccountId == 0 表示全部在线角色）触发或停止 Lua 剧本
    bool TriggerRoleActions(int targetAccountId, const CString& overrideScenario, int& outTriggered, CString& outErrMsg);
    int  StopRoleActions(int targetAccountId);
    void UpdateSessionWorkflow(int accountId, const RoleWorkflow& wf);
    bool IsAccountOnline(int accountId);

    // 获取当前批次统计快照
    void GetCurrentStats(BatchStatsNotify& outStats) const;

    // 启动批量登录（同时携带每个角色的独立流程表快照）
    bool StartBatch(
        const std::vector<AccountItem>& accountsToLogin,
        const AppConfig& config,
        const RoleWorkflowStore& workflowStore,
        CString& outErrMsg);

    // 单独令指定账号角色下线
    bool LogoutSingleAccount(int accountId);

    // 全部下线/停止（非阻塞）
    void RequestStop();

    // 停止并阻塞等待所有会话线程安全退出
    void StopAndWait();

    // ILoginProgressCallback
    virtual void OnLog(const CString& message);
    virtual void OnStageChanged(int accountId, LoginStatus status, int linkId, const CString& serverAddr, const CString& detail);
    virtual void OnDebugPacket(const CString& account, UINT cmdId, const CString& summary);

private:
    struct SessionEntry
    {
        BatchLoginScheduler* pScheduler;
        AccountItem          account;
        RoleWorkflow         workflow;
        size_t               orderIndex;
        volatile LONG        localCancelFlag;
        HANDLE               hThread;
        ILoginExecutor*      pOnlineExecutor; // 仅在线期间有效，受 m_cs 保护

        SessionEntry()
            : pScheduler(NULL)
            , orderIndex(0)
            , localCancelFlag(0)
            , hThread(NULL)
            , pOnlineExecutor(NULL)
        {
        }
    };

    static unsigned __stdcall CoordinatorThreadProc(void* pParam);
    static unsigned __stdcall SessionThreadProc(void* pParam);

    void RunCoordinator();
    void RunSession(SessionEntry* pEntry);

    void PostItemStatus(int accountId, LoginStatus status, int linkId, const CString& serverAddr, const CString& detail);
    void PostLogMessage(const CString& message);
    void PostStatsUpdate();
    void PostBatchFinished();

private:
    HWND                       m_notifyHwnd;
    HWND                       m_monitorHwnd;
    ILoginExecutorFactory*     m_pExecutorFactory;
    CustomLoginExecutorFactory m_defaultFactory;

    CRITICAL_SECTION           m_cs;
    CRITICAL_SECTION           m_staggerCs;
    HANDLE                     m_hLoginSemaphore;
    HANDLE                     m_hCoordinatorThread;
    volatile LONG              m_runningFlag;
    volatile LONG              m_globalCancelFlag;

    AppConfig                  m_config;
    std::vector<SessionEntry*> m_sessions;
    DWORD                      m_lastLoginStartTick;

    volatile LONG              m_totalCount;
    volatile LONG              m_onlineCount;
    volatile LONG              m_successCount;
    volatile LONG              m_failedCount;
    volatile LONG              m_offlineCount;
};
