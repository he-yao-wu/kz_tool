#pragma once

#include "AccountModel.h"
#include "ILoginExecutor.h"
#include "CustomLoginExecutor.h"
#include <vector>

#define WM_APP_ITEM_STATUS      (WM_APP + 101)
#define WM_APP_LOG_MESSAGE      (WM_APP + 102)
#define WM_APP_BATCH_FINISHED   (WM_APP + 103)
#define WM_APP_STATS_UPDATE     (WM_APP + 104)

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
    void SetExecutorFactory(ILoginExecutorFactory* pFactory);

    bool IsRunning() const;

    // 启动批量协议登录（支持登录并发限流 + 登录后全员保持在线心跳）
    bool StartBatch(
        const std::vector<AccountItem>& accountsToLogin,
        const AppConfig& config,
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

private:
    struct SessionEntry
    {
        BatchLoginScheduler* pScheduler;
        AccountItem          account;
        size_t               orderIndex;
        volatile LONG        localCancelFlag;
        HANDLE               hThread;

        SessionEntry()
            : pScheduler(NULL)
            , orderIndex(0)
            , localCancelFlag(0)
            , hThread(NULL)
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
