#include "stdafx.h"
#include "BatchLoginScheduler.h"
#include <process.h>

BatchLoginScheduler::BatchLoginScheduler()
    : m_notifyHwnd(NULL)
    , m_pExecutorFactory(&m_defaultFactory)
    , m_hLoginSemaphore(NULL)
    , m_hCoordinatorThread(NULL)
    , m_runningFlag(0)
    , m_globalCancelFlag(0)
    , m_lastLoginStartTick(0)
    , m_totalCount(0)
    , m_onlineCount(0)
    , m_successCount(0)
    , m_failedCount(0)
    , m_offlineCount(0)
{
    ::InitializeCriticalSection(&m_cs);
    ::InitializeCriticalSection(&m_staggerCs);
}

BatchLoginScheduler::~BatchLoginScheduler()
{
    StopAndWait();
    ::DeleteCriticalSection(&m_staggerCs);
    ::DeleteCriticalSection(&m_cs);
}

void BatchLoginScheduler::SetNotifyHwnd(HWND hWnd)
{
    m_notifyHwnd = hWnd;
}

void BatchLoginScheduler::SetExecutorFactory(ILoginExecutorFactory* pFactory)
{
    m_pExecutorFactory = (pFactory != NULL) ? pFactory : &m_defaultFactory;
}

bool BatchLoginScheduler::IsRunning() const
{
    return (::InterlockedCompareExchange(const_cast<volatile LONG*>(&m_runningFlag), 0, 0) != 0);
}

bool BatchLoginScheduler::StartBatch(
    const std::vector<AccountItem>& accountsToLogin,
    const AppConfig& config,
    CString& outErrMsg)
{
    if (IsRunning())
    {
        outErrMsg = _T("批量登录会话正在运行中，请先点击“全部下线/停止”。");
        return false;
    }

    if (accountsToLogin.empty())
    {
        outErrMsg = _T("请至少勾选一个需要登录的账号。");
        return false;
    }

    if (config.gameServerIp.IsEmpty() || config.gameServerPort <= 0)
    {
        outErrMsg = _T("请先在区服列表中选择目标服务器。");
        return false;
    }

    // 清理上次已完成线程句柄
    if (m_hCoordinatorThread != NULL)
    {
        ::WaitForSingleObject(m_hCoordinatorThread, INFINITE);
        ::CloseHandle(m_hCoordinatorThread);
        m_hCoordinatorThread = NULL;
    }

    int concurrency = config.maxConcurrency;
    if (concurrency < 1) concurrency = 1;
    if (concurrency > 32) concurrency = 32;

    if (m_hLoginSemaphore != NULL)
    {
        ::CloseHandle(m_hLoginSemaphore);
        m_hLoginSemaphore = NULL;
    }
    m_hLoginSemaphore = ::CreateSemaphore(NULL, concurrency, concurrency, NULL);
    if (m_hLoginSemaphore == NULL)
    {
        outErrMsg = _T("创建并发控制信号量失败。");
        return false;
    }

    ::EnterCriticalSection(&m_cs);
    for (size_t i = 0; i < m_sessions.size(); ++i)
    {
        delete m_sessions[i];
    }
    m_sessions.clear();
    m_config = config;
    m_lastLoginStartTick = 0;

    for (size_t i = 0; i < accountsToLogin.size(); ++i)
    {
        SessionEntry* pEntry = new SessionEntry();
        pEntry->pScheduler      = this;
        pEntry->account         = accountsToLogin[i];
        pEntry->orderIndex      = i;
        pEntry->localCancelFlag = 0;
        pEntry->hThread         = NULL;
        m_sessions.push_back(pEntry);
    }
    ::LeaveCriticalSection(&m_cs);

    ::InterlockedExchange(&m_globalCancelFlag, 0);
    ::InterlockedExchange(&m_totalCount, static_cast<LONG>(accountsToLogin.size()));
    ::InterlockedExchange(&m_onlineCount, 0);
    ::InterlockedExchange(&m_successCount, 0);
    ::InterlockedExchange(&m_failedCount, 0);
    ::InterlockedExchange(&m_offlineCount, 0);
    ::InterlockedExchange(&m_runningFlag, 1);

    unsigned threadId = 0;
    m_hCoordinatorThread = reinterpret_cast<HANDLE>(
        _beginthreadex(NULL, 0, &BatchLoginScheduler::CoordinatorThreadProc, this, 0, &threadId));

    if (m_hCoordinatorThread == NULL)
    {
        ::InterlockedExchange(&m_runningFlag, 0);
        outErrMsg = _T("创建后台调度线程失败。");
        return false;
    }

    return true;
}

bool BatchLoginScheduler::LogoutSingleAccount(int accountId)
{
    if (!IsRunning())
    {
        return false;
    }

    bool found = false;
    CString accName;
    ::EnterCriticalSection(&m_cs);
    for (size_t i = 0; i < m_sessions.size(); ++i)
    {
        if (m_sessions[i]->account.id == accountId)
        {
            ::InterlockedExchange(&m_sessions[i]->localCancelFlag, 1);
            accName = m_sessions[i]->account.account;
            found = true;
            break;
        }
    }
    ::LeaveCriticalSection(&m_cs);

    if (found)
    {
        CString msg;
        msg.Format(_T("[%s] 收到单独下线指令，正在断开连接..."), static_cast<LPCTSTR>(accName));
        PostLogMessage(msg);
    }
    return found;
}

void BatchLoginScheduler::RequestStop()
{
    if (IsRunning())
    {
        ::InterlockedExchange(&m_globalCancelFlag, 1);
        PostLogMessage(_T("收到全部下线/停止指令，正在安全断开所有角色连接..."));
    }
}

void BatchLoginScheduler::StopAndWait()
{
    ::InterlockedExchange(&m_globalCancelFlag, 1);
    if (m_hCoordinatorThread != NULL)
    {
        ::WaitForSingleObject(m_hCoordinatorThread, INFINITE);
        ::CloseHandle(m_hCoordinatorThread);
        m_hCoordinatorThread = NULL;
    }
    if (m_hLoginSemaphore != NULL)
    {
        ::CloseHandle(m_hLoginSemaphore);
        m_hLoginSemaphore = NULL;
    }
    ::EnterCriticalSection(&m_cs);
    for (size_t i = 0; i < m_sessions.size(); ++i)
    {
        delete m_sessions[i];
    }
    m_sessions.clear();
    ::LeaveCriticalSection(&m_cs);
    ::InterlockedExchange(&m_runningFlag, 0);
}

void BatchLoginScheduler::OnLog(const CString& message)
{
    PostLogMessage(message);
}

void BatchLoginScheduler::OnStageChanged(int accountId, LoginStatus status, int linkId, const CString& serverAddr, const CString& detail)
{
    PostItemStatus(accountId, status, linkId, serverAddr, detail);
}

unsigned __stdcall BatchLoginScheduler::CoordinatorThreadProc(void* pParam)
{
    BatchLoginScheduler* pSelf = reinterpret_cast<BatchLoginScheduler*>(pParam);
    if (pSelf != NULL)
    {
        pSelf->RunCoordinator();
    }
    return 0;
}

unsigned __stdcall BatchLoginScheduler::SessionThreadProc(void* pParam)
{
    SessionEntry* pEntry = reinterpret_cast<SessionEntry*>(pParam);
    if (pEntry != NULL && pEntry->pScheduler != NULL)
    {
        pEntry->pScheduler->RunSession(pEntry);
    }
    return 0;
}

void BatchLoginScheduler::RunCoordinator()
{
    CString serverLabel = m_config.gameServerName.IsEmpty() ? _T("目标服务器") : m_config.gameServerName;
    CString startLog;
    startLog.Format(_T("=== 开始批量协议登录：目标 [%s]，账号数 %d，并发 %d，间隔 %d ms，保持在线=%s ==="),
        static_cast<LPCTSTR>(serverLabel),
        static_cast<int>(m_totalCount),
        m_config.maxConcurrency,
        m_config.loginIntervalMs,
        m_config.keepOnline ? _T("是") : _T("否"));
    PostLogMessage(startLog);
    PostStatsUpdate();

    std::vector<HANDLE> handles;
    ::EnterCriticalSection(&m_cs);
    for (size_t i = 0; i < m_sessions.size(); ++i)
    {
        unsigned tid = 0;
        HANDLE hThread = reinterpret_cast<HANDLE>(
            _beginthreadex(NULL, 0, &BatchLoginScheduler::SessionThreadProc, m_sessions[i], 0, &tid));
        m_sessions[i]->hThread = hThread;
        if (hThread != NULL)
        {
            handles.push_back(hThread);
        }
    }
    ::LeaveCriticalSection(&m_cs);

    // 等待所有会话线程退出（每次最多等 MAXIMUM_WAIT_OBJECTS=64 个，兼容超多账号）
    for (size_t i = 0; i < handles.size(); ++i)
    {
        ::WaitForSingleObject(handles[i], INFINITE);
        ::CloseHandle(handles[i]);
    }

    CString endLog;
    endLog.Format(_T("=== 批量会话全部结束：总计 %d，成功登录 %d，失败 %d，已下线/取消 %d ==="),
        static_cast<int>(m_totalCount),
        static_cast<int>(m_successCount),
        static_cast<int>(m_failedCount),
        static_cast<int>(m_offlineCount));
    PostLogMessage(endLog);

    ::InterlockedExchange(&m_runningFlag, 0);
    PostBatchFinished();
}

void BatchLoginScheduler::RunSession(SessionEntry* pEntry)
{
    LoginContext ctx;
    ctx.account       = pEntry->account;
    ctx.config        = m_config;
    ctx.pGlobalCancel = &m_globalCancelFlag;
    ctx.pLocalCancel  = &pEntry->localCancelFlag;
    ctx.pCallback     = this;

    CString serverAddr = m_config.gameServerName.IsEmpty() ? _T("目标服务器") : m_config.gameServerName;

    // 1. 获取登录并发许可（可随时响应取消）
    bool acquiredSemaphore = false;
    while (!ctx.IsCancelled())
    {
        DWORD waitRet = ::WaitForSingleObject(m_hLoginSemaphore, 100);
        if (waitRet == WAIT_OBJECT_0)
        {
            acquiredSemaphore = true;
            break;
        }
    }

    if (!acquiredSemaphore || ctx.IsCancelled())
    {
        if (acquiredSemaphore)
        {
            ::ReleaseSemaphore(m_hLoginSemaphore, 1, NULL);
        }
        PostItemStatus(ctx.account.id, LOGIN_STATUS_CANCELLED, 0, serverAddr, _T("已取消"));
        ::InterlockedIncrement(&m_offlineCount);
        PostStatsUpdate();
        return;
    }

    // 2. 控制相邻登录发起间隔，避免瞬间并发冲击账号服
    if (m_config.loginIntervalMs > 0)
    {
        ::EnterCriticalSection(&m_staggerCs);
        DWORD now = ::GetTickCount();
        if (m_lastLoginStartTick != 0)
        {
            DWORD elapsed = now - m_lastLoginStartTick;
            if (static_cast<int>(elapsed) < m_config.loginIntervalMs)
            {
                int remain = m_config.loginIntervalMs - static_cast<int>(elapsed);
                SleepWithCancel(ctx, remain);
            }
        }
        m_lastLoginStartTick = ::GetTickCount();
        ::LeaveCriticalSection(&m_staggerCs);
    }

    if (ctx.IsCancelled())
    {
        ::ReleaseSemaphore(m_hLoginSemaphore, 1, NULL);
        PostItemStatus(ctx.account.id, LOGIN_STATUS_CANCELLED, 0, serverAddr, _T("已取消"));
        ::InterlockedIncrement(&m_offlineCount);
        PostStatsUpdate();
        return;
    }

    ILoginExecutor* pExecutor = m_pExecutorFactory->Create();
    if (pExecutor == NULL)
    {
        ::ReleaseSemaphore(m_hLoginSemaphore, 1, NULL);
        PostItemStatus(ctx.account.id, LOGIN_STATUS_FAILED, 0, serverAddr, _T("创建登录执行器失败"));
        ::InterlockedIncrement(&m_failedCount);
        PostStatsUpdate();
        return;
    }

    int linkId = 0;
    CString errMsg;
    bool ok = false;

    // 3. 连接 + 握手 + QueryID
    PostItemStatus(ctx.account.id, LOGIN_STATUS_CONNECTING, 0, serverAddr, _T("连接握手..."));
    ok = pExecutor->ConnectAndInit(ctx, linkId, errMsg);

    // 4. 提交账号密码
    if (ok && !ctx.IsCancelled())
    {
        PostItemStatus(ctx.account.id, LOGIN_STATUS_LOGGING_IN, linkId, serverAddr, _T("账号认证中..."));
        ok = pExecutor->SubmitAccountPassword(ctx, errMsg);
    }

    // 5. 查询账号下角色列表
    if (ok && !ctx.IsCancelled())
    {
        PostItemStatus(ctx.account.id, LOGIN_STATUS_SELECTING_ROLE, linkId, serverAddr, _T("读取角色列表..."));
        ok = pExecutor->QueryRoles(ctx, errMsg);
    }

    // 6. 选择目标角色并进入游戏
    if (ok && !ctx.IsCancelled())
    {
        CString stepText;
        stepText.Format(_T("进入角色[%s]..."), static_cast<LPCTSTR>(ctx.account.roleName));
        PostItemStatus(ctx.account.id, LOGIN_STATUS_SELECTING_ROLE, linkId, serverAddr, stepText);
        ok = pExecutor->SelectRoleAndEnterGame(ctx, errMsg);
    }

    // 登录阶段结束，立即释放并发信号量，让后续排队账号马上开始登录！
    ::ReleaseSemaphore(m_hLoginSemaphore, 1, NULL);

    if (ctx.IsCancelled())
    {
        pExecutor->Disconnect(ctx);
        delete pExecutor;
        PostItemStatus(ctx.account.id, LOGIN_STATUS_CANCELLED, linkId, serverAddr, _T("已取消"));
        ::InterlockedIncrement(&m_offlineCount);
        PostStatsUpdate();
        return;
    }

    if (!ok)
    {
        if (errMsg.IsEmpty())
        {
            errMsg = _T("登录流程失败");
        }
        pExecutor->Disconnect(ctx);
        delete pExecutor;

        CString logMsg;
        logMsg.Format(_T("[%s] 登录失败：%s"), static_cast<LPCTSTR>(ctx.account.account), static_cast<LPCTSTR>(errMsg));
        PostLogMessage(logMsg);

        PostItemStatus(ctx.account.id, LOGIN_STATUS_FAILED, linkId, serverAddr, errMsg);
        ::InterlockedIncrement(&m_failedCount);
        PostStatsUpdate();
        return;
    }

    // 登录成功！
    ::InterlockedIncrement(&m_successCount);

    if (m_config.keepOnline)
    {
        ::InterlockedIncrement(&m_onlineCount);
        CString onlineDetail;
        onlineDetail.Format(_T("角色[%s]在线"), static_cast<LPCTSTR>(ctx.account.roleName));
        PostItemStatus(ctx.account.id, LOGIN_STATUS_ONLINE, linkId, serverAddr, onlineDetail);
        PostStatsUpdate();

        CString disconnectReason;
        bool manualLogout = pExecutor->KeepOnline(ctx, disconnectReason);

        ::InterlockedDecrement(&m_onlineCount);
        ::InterlockedIncrement(&m_offlineCount);

        pExecutor->Disconnect(ctx);
        delete pExecutor;

        CString logMsg;
        logMsg.Format(_T("[%s] 角色[%s] 已下线：%s"),
            static_cast<LPCTSTR>(ctx.account.account),
            static_cast<LPCTSTR>(ctx.account.roleName),
            static_cast<LPCTSTR>(disconnectReason));
        PostLogMessage(logMsg);

        PostItemStatus(ctx.account.id,
            manualLogout ? LOGIN_STATUS_OFFLINE : LOGIN_STATUS_FAILED,
            linkId, serverAddr, disconnectReason);
        PostStatsUpdate();
    }
    else
    {
        pExecutor->Disconnect(ctx);
        delete pExecutor;

        CString okDetail;
        okDetail.Format(_T("角色[%s]已登录并断开"), static_cast<LPCTSTR>(ctx.account.roleName));
        PostItemStatus(ctx.account.id, LOGIN_STATUS_SUCCESS, linkId, serverAddr, okDetail);
        PostStatsUpdate();
    }
}

void BatchLoginScheduler::PostItemStatus(int accountId, LoginStatus status, int linkId, const CString& serverAddr, const CString& detail)
{
    if (m_notifyHwnd == NULL || !::IsWindow(m_notifyHwnd))
    {
        return;
    }

    ItemStatusNotify* pNotify = new ItemStatusNotify();
    pNotify->accountId  = accountId;
    pNotify->status     = status;
    pNotify->linkId     = linkId;
    pNotify->serverAddr = serverAddr;
    pNotify->detail     = detail;

    if (!::PostMessage(m_notifyHwnd, WM_APP_ITEM_STATUS, 0, reinterpret_cast<LPARAM>(pNotify)))
    {
        delete pNotify;
    }
}

void BatchLoginScheduler::PostLogMessage(const CString& message)
{
    if (m_notifyHwnd == NULL || !::IsWindow(m_notifyHwnd))
    {
        return;
    }

    CString* pMsg = new CString(message);
    if (!::PostMessage(m_notifyHwnd, WM_APP_LOG_MESSAGE, 0, reinterpret_cast<LPARAM>(pMsg)))
    {
        delete pMsg;
    }
}

void BatchLoginScheduler::PostStatsUpdate()
{
    if (m_notifyHwnd == NULL || !::IsWindow(m_notifyHwnd))
    {
        return;
    }

    BatchStatsNotify* pStats = new BatchStatsNotify();
    pStats->totalCount   = static_cast<int>(::InterlockedCompareExchange(&m_totalCount, 0, 0));
    pStats->onlineCount  = static_cast<int>(::InterlockedCompareExchange(&m_onlineCount, 0, 0));
    pStats->successCount = static_cast<int>(::InterlockedCompareExchange(&m_successCount, 0, 0));
    pStats->failedCount  = static_cast<int>(::InterlockedCompareExchange(&m_failedCount, 0, 0));
    pStats->offlineCount = static_cast<int>(::InterlockedCompareExchange(&m_offlineCount, 0, 0));

    if (!::PostMessage(m_notifyHwnd, WM_APP_STATS_UPDATE, 0, reinterpret_cast<LPARAM>(pStats)))
    {
        delete pStats;
    }
}

void BatchLoginScheduler::PostBatchFinished()
{
    if (m_notifyHwnd == NULL || !::IsWindow(m_notifyHwnd))
    {
        return;
    }

    BatchStatsNotify* pStats = new BatchStatsNotify();
    pStats->totalCount   = static_cast<int>(::InterlockedCompareExchange(&m_totalCount, 0, 0));
    pStats->onlineCount  = static_cast<int>(::InterlockedCompareExchange(&m_onlineCount, 0, 0));
    pStats->successCount = static_cast<int>(::InterlockedCompareExchange(&m_successCount, 0, 0));
    pStats->failedCount  = static_cast<int>(::InterlockedCompareExchange(&m_failedCount, 0, 0));
    pStats->offlineCount = static_cast<int>(::InterlockedCompareExchange(&m_offlineCount, 0, 0));

    if (!::PostMessage(m_notifyHwnd, WM_APP_BATCH_FINISHED, 0, reinterpret_cast<LPARAM>(pStats)))
    {
        delete pStats;
    }
}
