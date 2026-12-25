#include "stdafx.h"
#include "ClientGuiLoginExecutor.h"
#include "KzProtocolClient.h"
#include <vector>

namespace
{
    // ServerSelectWindow.xml & ServerSelectWin.lua 绝对坐标（以 Dragbox 左上角为原点）
    // Dragbox AbsoluteRect: l:20 t:8 r:367 b:576 => width = 347, height = 568
    const int kServerDragW         = 347;
    const int kServerDragH         = 568;
    const int kColistClickX        = 120;  // Colist l:36 r:311
    const int kColistRow0Y         = 90;   // Colist t:81 (VisibleHeader=False), 第 0 行中心
    const int kColistRowStepY      = 17;   // MultiColumnList 单行近似高度
    const int kAccountEditX        = 203;  // Account l:123 t:410 r:283 b:427
    const int kAccountEditY        = 418;
    const int kPasswordEditX       = 202;  // PassWord l:122 t:449 r:282 b:466
    const int kPasswordEditY       = 457;
    const int kLoginBtnX           = 83;   // AccountLogin l:44 t:491 r:122 b:534
    const int kLoginBtnY           = 512;

    // SelectRoleWindow2.xml & SelectRoleWindow2.lua 绝对坐标（以 Dragbox 左上角为原点）
    // Dragbox AbsoluteRect: l:0 t:0 r:186 b:590 => width = 186, height = 590, X 固定为 0
    const int kRoleDragH           = 590;
    const int kRoleSlotCenterX[4]  = { 93, 93, 91, 93 };
    const int kRoleSlotCenterY[4]  = { 93, 198, 303, 408 };
    const int kRolePageNextX       = 130;  // PageChange l:121 t:468 r:140 b:486
    const int kRolePageNextY       = 477;
    const int kRoleEnterBtnX       = 61;   // Button/Enter l:36 t:539 r:87 b:580
    const int kRoleEnterBtnY       = 559;

    struct FindPidWindowContext
    {
        DWORD targetPid;
        HWND  foundHwnd;
    };

    bool TryParseDirectSlotIndex(const CString& roleText, int& outSlotZeroBased)
    {
        CString s = roleText;
        s.Trim();
        if (s.IsEmpty())
        {
            return false;
        }
        if (s[0] == _T('#'))
        {
            s = s.Mid(1);
            s.Trim();
        }
        if (s.IsEmpty() || s.GetLength() > 2)
        {
            return false;
        }
        for (int i = 0; i < s.GetLength(); ++i)
        {
            if (s[i] < _T('0') || s[i] > _T('9'))
            {
                return false;
            }
        }
        int val = _ttoi(s);
        if (val >= 1 && val <= 16)
        {
            outSlotZeroBased = val - 1;
            return true;
        }
        return false;
    }

    CString ExtractServerPrefixFromTitle(const CString& title)
    {
        int sep = title.Find(_T("——"));
        if (sep <= 0)
        {
            return _T("");
        }
        CString prefix = title.Left(sep);
        prefix.Trim();
        return prefix;
    }
}

ClientGuiLoginExecutor::ClientGuiLoginExecutor()
    : m_hProcess(NULL)
    , m_dwProcessId(0)
    , m_hGameWnd(NULL)
    , m_resolvedRoleSlot(0)
    , m_closeClientOnDisconnect(true)
    , m_pProgressCallback(NULL)
    , m_accountId(0)
    , m_autoWorkflowOn(true)
    , m_inTimedNode(false)
    , m_activeNodeEndTick(0)
    , m_activeNodeReturnDefault(true)
{
    ::InitializeCriticalSection(&m_wfCs);
}

ClientGuiLoginExecutor::~ClientGuiLoginExecutor()
{
    m_actionRunner.StopAction(NULL, m_roleLabel, NULL);
    if (m_hProcess != NULL)
    {
        ::CloseHandle(m_hProcess);
        m_hProcess = NULL;
    }
    ::DeleteCriticalSection(&m_wfCs);
}

void ClientGuiLoginExecutor::OnActionLog(const CString& msg)
{
    if (m_pProgressCallback != NULL)
    {
        m_pProgressCallback->OnLog(msg);
    }
}

void ClientGuiLoginExecutor::OnActionStatus(const CString& statusText)
{
    if (m_pProgressCallback != NULL && m_accountId > 0)
    {
        CString detail;
        detail.Format(_T("PID:%lu %s"), static_cast<unsigned long>(m_dwProcessId), static_cast<LPCTSTR>(statusText));
        m_pProgressCallback->OnStageChanged(m_accountId, LOGIN_STATUS_ONLINE, static_cast<int>(m_dwProcessId), m_serverLabel, detail);
    }
}

bool ClientGuiLoginExecutor::TriggerRoleAction(const CString& scenarioName, CString& outErrMsg)
{
    if (!IsProcessAlive())
    {
        outErrMsg = _T("游戏客户端进程已退出");
        return false;
    }
    if (m_hGameWnd == NULL || !::IsWindow(m_hGameWnd))
    {
        m_hGameWnd = FindMainWindowByPid(m_dwProcessId);
    }
    return m_actionRunner.StartAction(m_hGameWnd, m_roleLabel, scenarioName, this, outErrMsg);
}

void ClientGuiLoginExecutor::StopRoleAction()
{
    ::EnterCriticalSection(&m_wfCs);
    m_inTimedNode = false;
    m_activeNodeTitle.Empty();
    m_activeNodeEndTick = 0;
    ::LeaveCriticalSection(&m_wfCs);
    m_actionRunner.StopAction(m_hGameWnd, m_roleLabel, this);
}

void ClientGuiLoginExecutor::UpdateRoleWorkflow(const RoleWorkflow& wf)
{
    ::EnterCriticalSection(&m_wfCs);
    m_workflow = wf;
    ::LeaveCriticalSection(&m_wfCs);

    CString logMsg;
    logMsg.Format(_T("[%s] 角色流程已热更新：%s"),
        static_cast<LPCTSTR>(m_roleLabel),
        static_cast<LPCTSTR>(RoleWorkflowStore::FormatSummary(wf)));
    OnActionLog(logMsg);
}

void ClientGuiLoginExecutor::PollRoleWorkflowTick(bool isInitialStart)
{
    RoleWorkflow wf;
    bool inTimed = false;
    DWORD endTick = 0;
    bool returnDef = true;
    CString activeTitle;

    ::EnterCriticalSection(&m_wfCs);
    wf = m_workflow;
    inTimed = m_inTimedNode;
    endTick = m_activeNodeEndTick;
    returnDef = m_activeNodeReturnDefault;
    activeTitle = m_activeNodeTitle;
    ::LeaveCriticalSection(&m_wfCs);

    if (!m_autoWorkflowOn || !wf.workflowEnabled)
    {
        return;
    }

    SYSTEMTIME st;
    ::GetLocalTime(&st);
    CString todayKey;
    todayKey.Format(_T("%04d-%02d-%02d"), st.wYear, st.wMonth, st.wDay);
    int nowMinuteOfDay = st.wHour * 60 + st.wMinute;
    DWORD nowTick = ::GetTickCount();

    // 1. 优先检查是否有到点的定时节点（或刚进游戏时正好处于某个定时节点窗口内）
    for (size_t i = 0; i < wf.nodes.size(); ++i)
    {
        const WorkflowNode& node = wf.nodes[i];
        if (!node.enabled || node.scriptParam.IsEmpty())
        {
            continue;
        }

        int nodeStartMin = node.hour * 60 + node.minute;
        bool shouldTrigger = false;

        if (isInitialStart && node.durationMinutes > 0 &&
            nowMinuteOfDay >= nodeStartMin && nowMinuteOfDay < nodeStartMin + node.durationMinutes)
        {
            shouldTrigger = true;
        }
        else if (st.wHour == node.hour && st.wMinute == node.minute)
        {
            std::map<int, CString>::iterator it = m_nodeLastTriggeredDate.find(node.id);
            if (it == m_nodeLastTriggeredDate.end() || it->second != todayKey)
            {
                shouldTrigger = true;
            }
        }

        if (shouldTrigger)
        {
            m_nodeLastTriggeredDate[node.id] = todayKey;

            int remainMs = 0;
            if (node.durationMinutes > 0)
            {
                int elapsedMin = nowMinuteOfDay - nodeStartMin;
                if (elapsedMin < 0) elapsedMin = 0;
                int remainMin = node.durationMinutes - elapsedMin;
                if (remainMin < 1) remainMin = 1;
                remainMs = remainMin * 60 * 1000;
            }

            ::EnterCriticalSection(&m_wfCs);
            m_inTimedNode = (remainMs > 0);
            m_activeNodeTitle = node.title.IsEmpty() ? node.scriptParam : node.title;
            m_activeNodeEndTick = (remainMs > 0) ? (nowTick + static_cast<DWORD>(remainMs)) : 0;
            m_activeNodeReturnDefault = node.returnToDefault;
            ::LeaveCriticalSection(&m_wfCs);

            CString logMsg;
            logMsg.Format(_T("[%s] 流程节点触发 (%02d:%02d)：%s -> %s"),
                static_cast<LPCTSTR>(m_roleLabel),
                node.hour, node.minute,
                static_cast<LPCTSTR>(node.title),
                static_cast<LPCTSTR>(node.scriptParam));
            OnActionLog(logMsg);

            CString err;
            TriggerRoleAction(node.scriptParam, err);
            return;
        }
    }

    // 2. 如果是刚进游戏且未命中当前定时节点，则直接进入本角色的常态功能
    if (isInitialStart)
    {
        if (!wf.defaultParam.IsEmpty())
        {
            CString logMsg;
            logMsg.Format(_T("[%s] 启动本角色常态功能：%s -> %s"),
                static_cast<LPCTSTR>(m_roleLabel),
                static_cast<LPCTSTR>(wf.defaultTitle.IsEmpty() ? wf.defaultParam : wf.defaultTitle),
                static_cast<LPCTSTR>(wf.defaultParam));
            OnActionLog(logMsg);

            CString err;
            TriggerRoleAction(wf.defaultParam, err);
        }
        return;
    }

    // 3. 若当前正在执行某个定时节点且已到持续时长，自动切回本角色的常态功能
    if (inTimed && endTick != 0 && static_cast<LONG>(nowTick - endTick) >= 0)
    {
        ::EnterCriticalSection(&m_wfCs);
        m_inTimedNode = false;
        m_activeNodeTitle.Empty();
        m_activeNodeEndTick = 0;
        ::LeaveCriticalSection(&m_wfCs);

        if (returnDef)
        {
            if (!wf.defaultParam.IsEmpty())
            {
                CString logMsg;
                logMsg.Format(_T("[%s] 定时节点[%s]结束，自动切回常态功能：%s"),
                    static_cast<LPCTSTR>(m_roleLabel),
                    static_cast<LPCTSTR>(activeTitle),
                    static_cast<LPCTSTR>(wf.defaultTitle.IsEmpty() ? wf.defaultParam : wf.defaultTitle));
                OnActionLog(logMsg);

                CString err;
                TriggerRoleAction(wf.defaultParam, err);
            }
            else
            {
                CString logMsg;
                logMsg.Format(_T("[%s] 定时节点[%s]结束，恢复原地待机"),
                    static_cast<LPCTSTR>(m_roleLabel),
                    static_cast<LPCTSTR>(activeTitle));
                OnActionLog(logMsg);
                m_actionRunner.StopAction(m_hGameWnd, m_roleLabel, NULL);
            }
        }
    }
}

CString ClientGuiLoginExecutor::ReadAutoUpdateParam(const CString& clientDir)
{
    CString iniPath = clientDir;
    if (!iniPath.IsEmpty() && iniPath[iniPath.GetLength() - 1] != _T('\\'))
    {
        iniPath += _T('\\');
    }
    iniPath += _T("client_config\\clientgui.ini");

    HANDLE hFile = ::CreateFile(iniPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
    {
        return _T("");
    }

    DWORD fileSize = ::GetFileSize(hFile, NULL);
    if (fileSize == INVALID_FILE_SIZE || fileSize == 0 || fileSize > 2 * 1024 * 1024)
    {
        ::CloseHandle(hFile);
        return _T("");
    }

    std::vector<char> buf(fileSize + 1, 0);
    DWORD bytesRead = 0;
    BOOL ok = ::ReadFile(hFile, &buf[0], fileSize, &bytesRead, NULL);
    ::CloseHandle(hFile);
    if (!ok || bytesRead == 0)
    {
        return _T("");
    }

    CString text = KzProtocolClient::GbkToWide(std::string(&buf[0], bytesRead));
    int start = 0;
    int totalLen = text.GetLength();
    while (start < totalLen)
    {
        int end = text.Find(_T('\n'), start);
        if (end == -1)
        {
            end = totalLen;
        }
        CString line = text.Mid(start, end - start);
        start = end + 1;

        line.Trim(_T(" \t\r\n"));
        if (line.IsEmpty() || line[0] == _T(';') || line[0] == _T('#') || line[0] == _T('['))
        {
            continue;
        }

        int eq = line.Find(_T('='));
        if (eq <= 0)
        {
            continue;
        }

        CString key = line.Left(eq);
        CString val = line.Mid(eq + 1);
        key.Trim();
        val.Trim();

        if (key.CompareNoCase(_T("autoupdateparam")) == 0)
        {
            if (val.CompareNoCase(_T("null")) == 0)
            {
                return _T("");
            }
            return val;
        }
    }

    return _T("");
}

bool ClientGuiLoginExecutor::ResolveRoleSlotIndex(const LoginContext& ctx, int& outSlotIndex, CString& outErrMsg)
{
    outSlotIndex = 0;
    m_resolvedRoleName = ctx.account.roleName;
    m_resolvedRoleName.Trim();

    if (m_resolvedRoleName.IsEmpty())
    {
        return true;
    }

    // 方式 1：允许直接填写 1~16 或 #1~#16 指定角色栏位序号
    int directSlot = 0;
    if (TryParseDirectSlotIndex(m_resolvedRoleName, directSlot))
    {
        outSlotIndex = directSlot;
        CString logMsg;
        logMsg.Format(_T("[%s] 使用指定角色槽位 #%d"),
            static_cast<LPCTSTR>(ctx.account.account), outSlotIndex + 1);
        ctx.Log(logMsg);
        return true;
    }

    // 方式 2：如果已有游戏服地址，先用极速协议查询角色列表，精确换算角色名 -> 槽位序号，并立即断开
    if (ctx.config.gameServerIp.IsEmpty() || ctx.config.gameServerPort <= 0)
    {
        CString warn;
        warn.Format(_T("[%s] 未获取游戏服地址，跳过角色槽位预查询，默认选择第 1 个角色"),
            static_cast<LPCTSTR>(ctx.account.account));
        ctx.Log(warn);
        return true;
    }

    KzProtocolClient probe;
    CString probeErr;
    int timeoutMs = (ctx.config.stepTimeoutMs > 0) ? ctx.config.stepTimeoutMs : 10000;
    if (timeoutMs > 8000)
    {
        timeoutMs = 8000;
    }

    if (!probe.ConnectAndHandshake(ctx.config.gameServerIp, ctx.config.gameServerPort, timeoutMs,
            ctx.pGlobalCancel, ctx.pLocalCancel, probeErr))
    {
        CString warn;
        warn.Format(_T("[%s] 角色槽位预查询连接失败(%s)，默认选择第 1 个角色"),
            static_cast<LPCTSTR>(ctx.account.account), static_cast<LPCTSTR>(probeErr));
        ctx.Log(warn);
        return true;
    }

    int linkId = 0;
    if (!probe.QueryId(timeoutMs, ctx.pGlobalCancel, ctx.pLocalCancel, linkId, probeErr))
    {
        probe.Close();
        return true;
    }

    if (!probe.LoginAccount(ctx.account.account, ctx.account.password, ctx.config.plateName,
            timeoutMs, ctx.pGlobalCancel, ctx.pLocalCancel, probeErr))
    {
        probe.Close();
        // 如果是明确的账号密码/封禁类错误，直接提前报出，避免盲目起客户端
        if (probeErr.Find(_T("密码")) != -1 || probeErr.Find(_T("账号")) != -1 ||
            probeErr.Find(_T("封")) != -1 || probeErr.Find(_T("不存在")) != -1)
        {
            outErrMsg = probeErr;
            return false;
        }
        CString warn;
        warn.Format(_T("[%s] 角色槽位预查询认证未完成(%s)，将直接由客户端登录并默认选第 1 个角色"),
            static_cast<LPCTSTR>(ctx.account.account), static_cast<LPCTSTR>(probeErr));
        ctx.Log(warn);
        return true;
    }

    std::vector<CString> roles;
    bool qOk = probe.QueryAccountChars(timeoutMs, ctx.pGlobalCancel, ctx.pLocalCancel, roles, probeErr);
    probe.Close();

    // 留一点短暂缓冲，让游戏服彻底清理刚才的预查询短连接
    SleepWithCancel(ctx, 350);

    if (!qOk || roles.empty())
    {
        return true;
    }

    int matchedIdx = -1;
    for (size_t i = 0; i < roles.size(); ++i)
    {
        if (roles[i] == m_resolvedRoleName)
        {
            matchedIdx = static_cast<int>(i);
            break;
        }
    }
    if (matchedIdx < 0)
    {
        for (size_t i = 0; i < roles.size(); ++i)
        {
            if (roles[i].CompareNoCase(m_resolvedRoleName) == 0)
            {
                matchedIdx = static_cast<int>(i);
                break;
            }
        }
    }

    if (matchedIdx >= 0)
    {
        outSlotIndex = matchedIdx;
        CString logMsg;
        logMsg.Format(_T("[%s] 预查询角色列表成功（共 %u 个），目标角色[%s]位于槽位 #%d"),
            static_cast<LPCTSTR>(ctx.account.account),
            static_cast<unsigned int>(roles.size()),
            static_cast<LPCTSTR>(roles[matchedIdx]),
            matchedIdx + 1);
        ctx.Log(logMsg);
        return true;
    }

    CString available;
    for (size_t i = 0; i < roles.size(); ++i)
    {
        if (i > 0) available += _T(" / ");
        available += roles[i];
    }
    CString warn;
    warn.Format(_T("[%s] 账号下未找到角色[%s]（可用角色：%s），将默认选择第 1 个角色"),
        static_cast<LPCTSTR>(ctx.account.account),
        static_cast<LPCTSTR>(m_resolvedRoleName),
        static_cast<LPCTSTR>(available));
    ctx.Log(warn);
    outSlotIndex = 0;
    return true;
}

BOOL CALLBACK ClientGuiLoginExecutor::EnumPidWindowProc(HWND hwnd, LPARAM lParam)
{
    FindPidWindowContext* pCtx = reinterpret_cast<FindPidWindowContext*>(lParam);
    if (pCtx == NULL)
    {
        return FALSE;
    }

    DWORD pid = 0;
    ::GetWindowThreadProcessId(hwnd, &pid);
    if (pid != pCtx->targetPid)
    {
        return TRUE;
    }

    if (!::IsWindowVisible(hwnd) || ::GetWindow(hwnd, GW_OWNER) != NULL)
    {
        return TRUE;
    }

    TCHAR cls[128] = { 0 };
    ::GetClassName(hwnd, cls, _countof(cls));
    if (_tcsicmp(cls, _T("DxFirst")) != 0)
    {
        return TRUE;
    }

    RECT rc = { 0 };
    ::GetClientRect(hwnd, &rc);
    if ((rc.right - rc.left) >= 400 && (rc.bottom - rc.top) >= 300)
    {
        pCtx->foundHwnd = hwnd;
        return FALSE;
    }

    return TRUE;
}

HWND ClientGuiLoginExecutor::FindMainWindowByPid(DWORD pid)
{
    FindPidWindowContext ctx;
    ctx.targetPid = pid;
    ctx.foundHwnd = NULL;
    ::EnumWindows(&ClientGuiLoginExecutor::EnumPidWindowProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.foundHwnd;
}

CString ClientGuiLoginExecutor::GetWindowTitleText(HWND hwnd)
{
    if (hwnd == NULL || !::IsWindow(hwnd))
    {
        return _T("");
    }
    TCHAR buf[256] = { 0 };
    ::GetWindowText(hwnd, buf, _countof(buf));
    return CString(buf);
}

bool ClientGuiLoginExecutor::GetClientSize(HWND hwnd, int& outW, int& outH)
{
    if (hwnd == NULL || !::IsWindow(hwnd))
    {
        return false;
    }
    if (::IsIconic(hwnd))
    {
        ::ShowWindow(hwnd, SW_RESTORE);
        ::Sleep(150);
    }
    RECT rc = { 0 };
    if (!::GetClientRect(hwnd, &rc))
    {
        return false;
    }
    outW = rc.right - rc.left;
    outH = rc.bottom - rc.top;
    return (outW >= 400 && outH >= 300);
}

bool ClientGuiLoginExecutor::IsProcessAlive() const
{
    if (m_hProcess == NULL)
    {
        return false;
    }
    return (::WaitForSingleObject(m_hProcess, 0) == WAIT_TIMEOUT);
}

void ClientGuiLoginExecutor::PostClientClick(HWND hwnd, int x, int y)
{
    LPARAM pt = MAKELPARAM(x, y);
    ::PostMessage(hwnd, WM_MOUSEMOVE, 0, pt);
    ::Sleep(35);
    ::PostMessage(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, pt);
    ::Sleep(45);
    ::PostMessage(hwnd, WM_LBUTTONUP, 0, pt);
    ::Sleep(50);
}

void ClientGuiLoginExecutor::PostVirtualKey(HWND hwnd, UINT vk)
{
    UINT scan = ::MapVirtualKey(vk, 0); // MAPVK_VK_TO_VSC
    LPARAM lDown = static_cast<LPARAM>(1u | (static_cast<DWORD>(scan) << 16));
    LPARAM lUp   = static_cast<LPARAM>(0xC0000001u | (static_cast<DWORD>(scan) << 16));
    ::PostMessage(hwnd, WM_KEYDOWN, static_cast<WPARAM>(vk), lDown);
    ::Sleep(12);
    ::PostMessage(hwnd, WM_KEYUP, static_cast<WPARAM>(vk), lUp);
    ::Sleep(12);
}

void ClientGuiLoginExecutor::ClearCeguiEditbox(HWND hwnd, int x, int y)
{
    PostClientClick(hwnd, x, y);
    ::Sleep(60);

    // CEGUI Editbox 响应 End + Backspace 与 Home + Delete，彻底清空 SaveId 残留文本
    PostVirtualKey(hwnd, VK_END);
    for (int i = 0; i < 40; ++i)
    {
        ::PostMessage(hwnd, WM_KEYDOWN, VK_BACK, 1);
        ::PostMessage(hwnd, WM_KEYUP, VK_BACK, static_cast<LPARAM>(0xC0000001u));
    }
    ::Sleep(40);
    PostVirtualKey(hwnd, VK_HOME);
    for (int i = 0; i < 40; ++i)
    {
        ::PostMessage(hwnd, WM_KEYDOWN, VK_DELETE, 1);
        ::PostMessage(hwnd, WM_KEYUP, VK_DELETE, static_cast<LPARAM>(0xC0000001u));
    }
    ::Sleep(50);
}

void ClientGuiLoginExecutor::PostGbkText(HWND hwnd, const CString& text)
{
    std::string gbk = KzProtocolClient::WideToGbk(text);
    for (size_t i = 0; i < gbk.size(); ++i)
    {
        unsigned char ch = static_cast<unsigned char>(gbk[i]);
        ::PostMessage(hwnd, WM_CHAR, static_cast<WPARAM>(ch), 1);
        ::Sleep(18);
    }
}

bool ClientGuiLoginExecutor::WaitServerSelectReadyAndPick(const LoginContext& ctx, CString& outErrMsg)
{
    // 客户端首次加载资源可能需要 5~25 秒（多开几十个客户端时磁盘 IO 会变慢）
    int waitLimitMs = ctx.config.stepTimeoutMs * 2;
    if (waitLimitMs < 35000)
    {
        waitLimitMs = 35000;
    }

    DWORD startTick = ::GetTickCount();
    bool screenReady = false;
    CString selectedServer;

    while (!ctx.IsCancelled())
    {
        if (!IsProcessAlive())
        {
            outErrMsg = _T("游戏客户端在加载选服界面前已退出（可能触发自动更新或达到多开上限）");
            return false;
        }

        if (m_hGameWnd == NULL || !::IsWindow(m_hGameWnd))
        {
            m_hGameWnd = FindMainWindowByPid(m_dwProcessId);
        }

        if (m_hGameWnd != NULL)
        {
            int cw = 0, ch = 0;
            if (GetClientSize(m_hGameWnd, cw, ch))
            {
                int dragX = (cw - kServerDragW) / 2;
                int dragY = (ch - kServerDragH) / 2;

                // 点击服务器列表第 0 行：只有退出 LoadingMode 且区服列表加载完成后，标题才会变为 "<服名>——..."
                PostClientClick(m_hGameWnd, dragX + kColistClickX, dragY + kColistRow0Y);
                if (!SleepWithCancel(ctx, 250))
                {
                    return false;
                }

                CString title = GetWindowTitleText(m_hGameWnd);
                selectedServer = ExtractServerPrefixFromTitle(title);
                if (!selectedServer.IsEmpty())
                {
                    screenReady = true;
                    break;
                }
            }
        }

        if (static_cast<int>(::GetTickCount() - startTick) >= waitLimitMs)
        {
            outErrMsg = _T("等待客户端加载选服界面超时");
            return false;
        }

        if (!SleepWithCancel(ctx, 400))
        {
            return false;
        }
    }

    if (!screenReady || ctx.IsCancelled())
    {
        return false;
    }

    // 如果配置了目标服务器名且当前第 0 行不是目标服务器，则依次点击第 1..15 行并通过窗口标题校验
    CString targetServer = ctx.config.gameServerName;
    targetServer.Trim();
    if (!targetServer.IsEmpty() && selectedServer != targetServer)
    {
        int cw = 0, ch = 0;
        if (GetClientSize(m_hGameWnd, cw, ch))
        {
            int dragX = (cw - kServerDragW) / 2;
            int dragY = (ch - kServerDragH) / 2;

            for (int row = 1; row < 16 && !ctx.IsCancelled(); ++row)
            {
                PostClientClick(m_hGameWnd, dragX + kColistClickX, dragY + kColistRow0Y + row * kColistRowStepY);
                if (!SleepWithCancel(ctx, 180))
                {
                    return false;
                }
                CString cur = ExtractServerPrefixFromTitle(GetWindowTitleText(m_hGameWnd));
                if (cur == targetServer || (!cur.IsEmpty() && cur.Find(targetServer) != -1))
                {
                    selectedServer = cur;
                    break;
                }
            }
        }
    }

    CString logMsg;
    logMsg.Format(_T("[%s] 客户端(PID=%lu) 选服界面就绪，已选中服务器：%s"),
        static_cast<LPCTSTR>(ctx.account.account),
        static_cast<unsigned long>(m_dwProcessId),
        static_cast<LPCTSTR>(selectedServer));
    ctx.Log(logMsg);
    return true;
}

bool ClientGuiLoginExecutor::ConnectAndInit(const LoginContext& ctx, int& outLinkId, CString& outErrMsg)
{
    outLinkId = 0;
    m_closeClientOnDisconnect = true;
    m_resolvedRoleSlot = 0;
    m_pProgressCallback = ctx.pCallback;
    m_accountId = ctx.account.id;
    m_serverLabel = ctx.config.gameServerName.IsEmpty() ? _T("目标服务器") : ctx.config.gameServerName;
    m_roleLabel = ctx.account.roleName.IsEmpty() ? ctx.account.account : ctx.account.roleName;
    m_autoWorkflowOn = ctx.config.autoRunRoleAction;

    ::EnterCriticalSection(&m_wfCs);
    m_workflow = ctx.workflow;
    m_inTimedNode = false;
    m_activeNodeTitle.Empty();
    m_activeNodeEndTick = 0;
    m_nodeLastTriggeredDate.clear();
    ::LeaveCriticalSection(&m_wfCs);

    // 1. 校验客户端 exe 路径
    CString exePath = ctx.config.clientExePath;
    exePath.Trim();
    if (exePath.IsEmpty() || ::GetFileAttributes(exePath) == INVALID_FILE_ATTRIBUTES)
    {
        outErrMsg = _T("未找到游戏客户端程序，请先选择正确的 ClientGUI_r.exe 路径");
        return false;
    }

    // 2. 先解析目标角色槽位（若服务器可达则快速协议查询角色索引，耗时约 0.1 秒）
    if (!ResolveRoleSlotIndex(ctx, m_resolvedRoleSlot, outErrMsg))
    {
        return false;
    }
    if (ctx.IsCancelled())
    {
        return false;
    }

    // 3. 提取客户端工作目录并检查 autoupdateparam
    CString clientDir;
    int slashPos = exePath.ReverseFind(_T('\\'));
    if (slashPos > 0)
    {
        clientDir = exePath.Left(slashPos);
    }

    CString autoParam = ReadAutoUpdateParam(clientDir);
    CString cmdLine;
    if (!autoParam.IsEmpty())
    {
        cmdLine.Format(_T("\"%s\" %s"), static_cast<LPCTSTR>(exePath), static_cast<LPCTSTR>(autoParam));
    }
    else
    {
        cmdLine.Format(_T("\"%s\""), static_cast<LPCTSTR>(exePath));
    }

    std::vector<TCHAR> cmdBuf(cmdLine.GetLength() + 1, 0);
    _tcscpy_s(&cmdBuf[0], cmdBuf.size(), cmdLine);

    STARTUPINFO si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWNORMAL;

    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));

    if (!::CreateProcess(
            exePath,
            &cmdBuf[0],
            NULL,
            NULL,
            FALSE,
            0,
            NULL,
            clientDir.IsEmpty() ? NULL : static_cast<LPCTSTR>(clientDir),
            &si,
            &pi))
    {
        DWORD err = ::GetLastError();
        outErrMsg.Format(_T("启动客户端失败（错误码=%lu）"), static_cast<unsigned long>(err));
        return false;
    }

    ::CloseHandle(pi.hThread);
    m_hProcess    = pi.hProcess;
    m_dwProcessId = pi.dwProcessId;
    outLinkId     = static_cast<int>(m_dwProcessId);

    CString launchLog;
    launchLog.Format(_T("[%s] 已启动客户端进程 PID=%lu，等待登录界面加载..."),
        static_cast<LPCTSTR>(ctx.account.account),
        static_cast<unsigned long>(m_dwProcessId));
    ctx.Log(launchLog);

    // 4. 等待窗口创建与选服界面就绪，并选中目标服务器
    return WaitServerSelectReadyAndPick(ctx, outErrMsg);
}

bool ClientGuiLoginExecutor::SubmitAccountPassword(const LoginContext& ctx, CString& outErrMsg)
{
    if (!IsProcessAlive() || m_hGameWnd == NULL || !::IsWindow(m_hGameWnd))
    {
        outErrMsg = _T("客户端窗口已关闭，无法填写账号密码");
        return false;
    }

    int cw = 0, ch = 0;
    if (!GetClientSize(m_hGameWnd, cw, ch))
    {
        outErrMsg = _T("获取客户端窗口尺寸失败");
        return false;
    }

    int dragX = (cw - kServerDragW) / 2;
    int dragY = (ch - kServerDragH) / 2;

    // 1. 清空并输入账号
    ClearCeguiEditbox(m_hGameWnd, dragX + kAccountEditX, dragY + kAccountEditY);
    if (ctx.IsCancelled())
    {
        return false;
    }
    PostGbkText(m_hGameWnd, ctx.account.account);
    if (!SleepWithCancel(ctx, 150))
    {
        return false;
    }

    // 2. 清空并输入密码
    ClearCeguiEditbox(m_hGameWnd, dragX + kPasswordEditX, dragY + kPasswordEditY);
    if (ctx.IsCancelled())
    {
        return false;
    }
    PostGbkText(m_hGameWnd, ctx.account.password);
    if (!SleepWithCancel(ctx, 180))
    {
        return false;
    }

    // 3. 点击“确定”登录按钮
    PostClientClick(m_hGameWnd, dragX + kLoginBtnX, dragY + kLoginBtnY);

    CString logMsg;
    logMsg.Format(_T("[%s] 客户端(PID=%lu) 已提交账号密码，等待进入选角界面..."),
        static_cast<LPCTSTR>(ctx.account.account),
        static_cast<unsigned long>(m_dwProcessId));
    ctx.Log(logMsg);
    return true;
}

bool ClientGuiLoginExecutor::QueryRoles(const LoginContext& ctx, CString& outErrMsg)
{
    int waitMs = ctx.config.clientLoginWaitMs;
    if (waitMs < 2000)
    {
        waitMs = 2000;
    }

    int elapsed = 0;
    while (elapsed < waitMs)
    {
        if (ctx.IsCancelled())
        {
            return false;
        }
        if (!IsProcessAlive() || m_hGameWnd == NULL || !::IsWindow(m_hGameWnd))
        {
            outErrMsg = _T("等待选角界面期间客户端已退出");
            return false;
        }
        int slice = (waitMs - elapsed > 200) ? 200 : (waitMs - elapsed);
        ::Sleep(slice);
        elapsed += slice;
    }

    return true;
}

bool ClientGuiLoginExecutor::SelectRoleAndEnterGame(const LoginContext& ctx, CString& outErrMsg)
{
    if (!IsProcessAlive() || m_hGameWnd == NULL || !::IsWindow(m_hGameWnd))
    {
        outErrMsg = _T("选角时客户端窗口已关闭");
        return false;
    }

    int cw = 0, ch = 0;
    if (!GetClientSize(m_hGameWnd, cw, ch))
    {
        outErrMsg = _T("获取客户端窗口尺寸失败");
        return false;
    }

    int roleDragY = (ch - kRoleDragH) / 2;
    int pageIndex = m_resolvedRoleSlot / 4;
    int slotInPage = m_resolvedRoleSlot % 4;

    // 如目标角色在后续页，先点击翻页按钮
    for (int p = 0; p < pageIndex && !ctx.IsCancelled(); ++p)
    {
        PostClientClick(m_hGameWnd, kRolePageNextX, roleDragY + kRolePageNextY);
        if (!SleepWithCancel(ctx, 350))
        {
            return false;
        }
    }

    // 选中目标角色头像框
    PostClientClick(m_hGameWnd, kRoleSlotCenterX[slotInPage], roleDragY + kRoleSlotCenterY[slotInPage]);
    if (!SleepWithCancel(ctx, 450))
    {
        return false;
    }

    // 点击“进入游戏”按钮
    PostClientClick(m_hGameWnd, kRoleEnterBtnX, roleDragY + kRoleEnterBtnY);
    if (!SleepWithCancel(ctx, 900))
    {
        return false;
    }

    if (!IsProcessAlive())
    {
        outErrMsg = _T("点击进入游戏后客户端异常退出");
        return false;
    }

    // 登录成功：如果不勾选保持托管（keepOnline=false），Disconnect 时保留游戏客户端继续运行
    m_closeClientOnDisconnect = ctx.config.keepOnline;

    CString logMsg;
    logMsg.Format(_T("[%s] 客户端(PID=%lu) 已自动选择角色[%s](槽位#%d)并进入游戏！"),
        static_cast<LPCTSTR>(ctx.account.account),
        static_cast<unsigned long>(m_dwProcessId),
        static_cast<LPCTSTR>(m_resolvedRoleName.IsEmpty() ? _T("默认1号位") : m_resolvedRoleName),
        m_resolvedRoleSlot + 1);
    ctx.Log(logMsg);
    return true;
}

bool ClientGuiLoginExecutor::KeepOnline(const LoginContext& ctx, CString& outDisconnectReason)
{
    // 进游戏后等待场景稳定 2.5 秒，按本角色独立流程表启动常态功能或当前定时节点
    if (SleepWithCancel(ctx, 2500) && IsProcessAlive())
    {
        PollRoleWorkflowTick(true);
    }

    DWORD lastWfCheckTick = ::GetTickCount();

    // 托管监控游戏客户端进程 + 每秒轮询本角色的定时流程表
    while (!ctx.IsCancelled())
    {
        if (m_hProcess == NULL)
        {
            outDisconnectReason = _T("客户端句柄已释放");
            m_closeClientOnDisconnect = false;
            return true;
        }

        DWORD waitRet = ::WaitForSingleObject(m_hProcess, 250);
        if (waitRet == WAIT_OBJECT_0)
        {
            outDisconnectReason = _T("客户端窗口已手动关闭");
            m_closeClientOnDisconnect = false;
            return true;
        }

        DWORD nowTick = ::GetTickCount();
        if (nowTick - lastWfCheckTick >= 1000)
        {
            lastWfCheckTick = nowTick;
            PollRoleWorkflowTick(false);
        }
    }

    outDisconnectReason = _T("已关闭客户端");
    m_closeClientOnDisconnect = true;
    return true;
}

void ClientGuiLoginExecutor::Disconnect(const LoginContext& ctx)
{
    UNREFERENCED_PARAMETER(ctx);

    m_actionRunner.StopAction(m_closeClientOnDisconnect ? m_hGameWnd : NULL, m_roleLabel, NULL);

    if (m_hProcess != NULL)
    {
        if (m_closeClientOnDisconnect && IsProcessAlive())
        {
            // 按 cWindow.cpp:537 协议，WM_CLOSE 且 wParam=1 会直接投递 WM_QUIT 优雅退出
            if (m_hGameWnd == NULL || !::IsWindow(m_hGameWnd))
            {
                m_hGameWnd = FindMainWindowByPid(m_dwProcessId);
            }
            if (m_hGameWnd != NULL && ::IsWindow(m_hGameWnd))
            {
                ::PostMessage(m_hGameWnd, WM_CLOSE, 1, 0);
            }

            if (::WaitForSingleObject(m_hProcess, 2500) == WAIT_TIMEOUT)
            {
                ::TerminateProcess(m_hProcess, 0);
                ::WaitForSingleObject(m_hProcess, 1000);
            }
        }

        ::CloseHandle(m_hProcess);
        m_hProcess = NULL;
    }

    m_hGameWnd = NULL;
    m_dwProcessId = 0;
}
