#include "stdafx.h"
#include "BatchLoginScheduler.h"
#include "ClientGuiLoginExecutor.h"
#include <process.h>

BatchLoginScheduler::BatchLoginScheduler()
    : m_notifyHwnd(NULL)
    , m_monitorHwnd(NULL)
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

void BatchLoginScheduler::SetMonitorHwnd(HWND hWnd)
{
    ::EnterCriticalSection(&m_cs);
    m_monitorHwnd = hWnd;
    ::LeaveCriticalSection(&m_cs);
}

void BatchLoginScheduler::GetOnlineAccounts(std::vector<OnlineAccountBrief>& outOnline)
{
    outOnline.clear();
    ::EnterCriticalSection(&m_cs);
    for (size_t i = 0; i < m_sessions.size(); ++i)
    {
        if (m_sessions[i]->pOnlineExecutor != NULL)
        {
            OnlineAccountBrief brief;
            brief.accountId = m_sessions[i]->account.id;
            brief.displayLabel.Format(_T("%s (%s)"),
                static_cast<LPCTSTR>(m_sessions[i]->account.account),
                static_cast<LPCTSTR>(m_sessions[i]->account.roleName));
            outOnline.push_back(brief);
        }
    }
    ::LeaveCriticalSection(&m_cs);
}

bool BatchLoginScheduler::SendDebugCommand(int targetAccountId, UINT cmdId, const CString& cmdText, int& outSentCount, CString& outErrMsg)
{
    outSentCount = 0;
    if (cmdText.IsEmpty())
    {
        outErrMsg = _T("测试命令内容不能为空。");
        return false;
    }

    ::EnterCriticalSection(&m_cs);
    for (size_t i = 0; i < m_sessions.size(); ++i)
    {
        SessionEntry* pEntry = m_sessions[i];
        if (pEntry->pOnlineExecutor == NULL)
        {
            continue;
        }
        if (targetAccountId != 0 && pEntry->account.id != targetAccountId)
        {
            continue;
        }
        if (pEntry->pOnlineExecutor->SendCustomCommand(cmdId, cmdText))
        {
            ++outSentCount;
        }
    }
    ::LeaveCriticalSection(&m_cs);

    if (outSentCount == 0)
    {
        outErrMsg = _T("当前没有符合条件的在线测试账号。");
        return false;
    }

    CString logMsg;
    logMsg.Format(_T("[内网调试发包] 已向 %d 个在线会话发送 Cmd=%u: %s"),
        outSentCount, cmdId, static_cast<LPCTSTR>(cmdText));
    PostLogMessage(logMsg);
    return true;
}

bool BatchLoginScheduler::TriggerRoleActions(
    int targetAccountId,
    const CString& overrideScenario,
    int& outTriggered,
    CString& outErrMsg)
{
    outTriggered = 0;
    CString lastErr;

    ::EnterCriticalSection(&m_cs);
    for (size_t i = 0; i < m_sessions.size(); ++i)
    {
        SessionEntry* pEntry = m_sessions[i];
        if (pEntry->pOnlineExecutor == NULL)
        {
            continue;
        }
        if (targetAccountId != 0 && pEntry->account.id != targetAccountId)
        {
            continue;
        }

        CString scenario = overrideScenario.IsEmpty() ? pEntry->workflow.defaultParam : overrideScenario;
        scenario.Trim();
        if (scenario.IsEmpty())
        {
            if (targetAccountId != 0)
            {
                lastErr = _T("该角色未配置可执行的剧本名称，请先在“流程设置”中配置。");
            }
            continue;
        }

        CString oneErr;
        if (pEntry->pOnlineExecutor->TriggerRoleAction(scenario, oneErr))
        {
            ++outTriggered;
        }
        else if (!oneErr.IsEmpty())
        {
            lastErr = oneErr;
        }
    }
    ::LeaveCriticalSection(&m_cs);

    if (outTriggered == 0)
    {
        outErrMsg = lastErr.IsEmpty() ? _T("当前没有符合条件的在线客户端角色（或未配置剧本）。") : lastErr;
        return false;
    }
    return true;
}

int BatchLoginScheduler::StopRoleActions(int targetAccountId)
{
    int stopped = 0;
    ::EnterCriticalSection(&m_cs);
    for (size_t i = 0; i < m_sessions.size(); ++i)
    {
        SessionEntry* pEntry = m_sessions[i];
        if (pEntry->pOnlineExecutor == NULL)
        {
            continue;
        }
        if (targetAccountId != 0 && pEntry->account.id != targetAccountId)
        {
            continue;
        }
        pEntry->pOnlineExecutor->StopRoleAction();
        ++stopped;
    }
    ::LeaveCriticalSection(&m_cs);
    return stopped;
}

void BatchLoginScheduler::UpdateSessionWorkflow(int accountId, const RoleWorkflow& wf)
{
    ::EnterCriticalSection(&m_cs);
    for (size_t i = 0; i < m_sessions.size(); ++i)
    {
        if (m_sessions[i]->account.id == accountId)
        {
            m_sessions[i]->workflow = wf;
            if (m_sessions[i]->pOnlineExecutor != NULL)
            {
                m_sessions[i]->pOnlineExecutor->UpdateRoleWorkflow(wf);
            }
            break;
        }
    }
    ::LeaveCriticalSection(&m_cs);
}

bool BatchLoginScheduler::IsAccountOnline(int accountId)
{
    bool online = false;
    ::EnterCriticalSection(&m_cs);
    for (size_t i = 0; i < m_sessions.size(); ++i)
    {
        if (m_sessions[i]->account.id == accountId && m_sessions[i]->pOnlineExecutor != NULL)
        {
            online = true;
            break;
        }
    }
    ::LeaveCriticalSection(&m_cs);
    return online;
}

void BatchLoginScheduler::GetCurrentStats(BatchStatsNotify& outStats) const
{
    outStats.totalCount   = static_cast<int>(::InterlockedCompareExchange(const_cast<volatile LONG*>(&m_totalCount), 0, 0));
    outStats.onlineCount  = static_cast<int>(::InterlockedCompareExchange(const_cast<volatile LONG*>(&m_onlineCount), 0, 0));
    outStats.successCount = static_cast<int>(::InterlockedCompareExchange(const_cast<volatile LONG*>(&m_successCount), 0, 0));
    outStats.failedCount  = static_cast<int>(::InterlockedCompareExchange(const_cast<volatile LONG*>(&m_failedCount), 0, 0));
    outStats.offlineCount = static_cast<int>(::InterlockedCompareExchange(const_cast<volatile LONG*>(&m_offlineCount), 0, 0));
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
    const RoleWorkflowStore& workflowStore,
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

    if (config.runMode == RUN_MODE_CLIENT_GUI)
    {
        CString exePath = config.clientExePath;
        exePath.Trim();
        if (exePath.IsEmpty() || ::GetFileAttributes(exePath) == INVALID_FILE_ATTRIBUTES)
        {
            outErrMsg = _T("请先选择有效的游戏客户端程序 (ClientGUI_r.exe)。");
            return false;
        }
    }
    else
    {
        if (config.gameServerIp.IsEmpty() || config.gameServerPort <= 0)
        {
            outErrMsg = _T("请先在区服列表中选择目标服务器。");
            return false;
        }
    }

    // 清理上次已完成线程句柄
    if (m_hCoordinatorThread != NULL)
    {
        ::WaitForSingleObject(m_hCoordinatorThread, INFINITE);
        ::CloseHandle(m_hCoordinatorThread);
        m_hCoordinatorThread = NULL;
    }

    // 固定为 1：逐个依次轮转登录，登录成功后立即释放名额并保持在线
    int concurrency = 1;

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
        pEntry->workflow        = workflowStore.GetWorkflow(RoleWorkflowStore::MakeRoleKey(accountsToLogin[i]));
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

void BatchLoginScheduler::OnDebugPacket(const CString& account, UINT cmdId, const CString& summary)
{
    HWND hMon = NULL;
    ::EnterCriticalSection(&m_cs);
    hMon = m_monitorHwnd;
    ::LeaveCriticalSection(&m_cs);

    if (hMon == NULL || !::IsWindow(hMon))
    {
        return;
    }

    CString* pLine = new CString();
    pLine->Format(_T("[%s] Cmd=%u | %s"),
        static_cast<LPCTSTR>(account),
        cmdId,
        static_cast<LPCTSTR>(summary));
    if (!::PostMessage(hMon, WM_APP_DEBUG_PACKET, 0, reinterpret_cast<LPARAM>(pLine)))
    {
        delete pLine;
    }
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
    if (m_config.runMode == RUN_MODE_CLIENT_GUI)
    {
        startLog.Format(_T("=== 开始批量启动客户端：目标 [%s]，账号数 %d，间隔 %d ms，托管进程=%s ==="),
            static_cast<LPCTSTR>(serverLabel),
            static_cast<int>(m_totalCount),
            m_config.loginIntervalMs,
            m_config.keepOnline ? _T("是") : _T("否"));
    }
    else
    {
        startLog.Format(_T("=== 开始批量协议登录：目标 [%s]，账号数 %d，间隔 %d ms，保持在线=%s ==="),
            static_cast<LPCTSTR>(serverLabel),
            static_cast<int>(m_totalCount),
            m_config.loginIntervalMs,
            m_config.keepOnline ? _T("是") : _T("否"));
    }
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
    ctx.workflow      = pEntry->workflow;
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

    const bool isClientMode = (m_config.runMode == RUN_MODE_CLIENT_GUI);
    ILoginExecutor* pExecutor = isClientMode
        ? static_cast<ILoginExecutor*>(new ClientGuiLoginExecutor())
        : m_pExecutorFactory->Create();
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

    // 3. 连接握手 / 启动客户端并等待选服界面
    PostItemStatus(ctx.account.id, LOGIN_STATUS_CONNECTING, 0, serverAddr,
        isClientMode ? _T("启动客户端/选服...") : _T("连接握手..."));
    ok = pExecutor->ConnectAndInit(ctx, linkId, errMsg);

    // 4. 提交账号密码
    if (ok && !ctx.IsCancelled())
    {
        PostItemStatus(ctx.account.id, LOGIN_STATUS_LOGGING_IN, linkId, serverAddr,
            isClientMode ? _T("填账密登录中...") : _T("账号认证中..."));
        ok = pExecutor->SubmitAccountPassword(ctx, errMsg);
    }

    // 5. 查询账号下角色列表 / 等待选角界面加载
    if (ok && !ctx.IsCancelled())
    {
        PostItemStatus(ctx.account.id, LOGIN_STATUS_SELECTING_ROLE, linkId, serverAddr,
            isClientMode ? _T("等待选角界面...") : _T("读取角色列表..."));
        ok = pExecutor->QueryRoles(ctx, errMsg);
    }

    // 6. 选择目标角色并进入游戏
    if (ok && !ctx.IsCancelled())
    {
        CString stepText;
        stepText.Format(isClientMode ? _T("选角[%s]进游戏...") : _T("进入角色[%s]..."),
            static_cast<LPCTSTR>(ctx.account.roleName));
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
        ::EnterCriticalSection(&m_cs);
        pEntry->pOnlineExecutor = pExecutor;
        ::LeaveCriticalSection(&m_cs);

        ::InterlockedIncrement(&m_onlineCount);
        CString onlineDetail;
        if (isClientMode)
        {
            onlineDetail.Format(_T("PID:%d 角色[%s]已进游戏"),
                linkId, static_cast<LPCTSTR>(ctx.account.roleName));
        }
        else
        {
            onlineDetail.Format(_T("角色[%s]在线"), static_cast<LPCTSTR>(ctx.account.roleName));
        }
        PostItemStatus(ctx.account.id, LOGIN_STATUS_ONLINE, linkId, serverAddr, onlineDetail);
        PostStatsUpdate();

        CString disconnectReason;
        bool manualLogout = pExecutor->KeepOnline(ctx, disconnectReason);

        ::EnterCriticalSection(&m_cs);
        pEntry->pOnlineExecutor = NULL;
        ::LeaveCriticalSection(&m_cs);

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
        if (isClientMode)
        {
            okDetail.Format(_T("PID:%d 角色[%s]已进游戏"),
                linkId, static_cast<LPCTSTR>(ctx.account.roleName));
        }
        else
        {
            okDetail.Format(_T("角色[%s]已登录并断开"), static_cast<LPCTSTR>(ctx.account.roleName));
        }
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
