#include "stdafx.h"
#include "KzBatchLogin.h"
#include "KzBatchLoginDlg.h"
#include "AccountEditDlg.h"
#include "RoleWorkflowDlg.h"
#include "ConfigManager.h"
#include <process.h>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

#define IDT_AUTH_HEARTBEAT            2001
#define AUTH_HEARTBEAT_INTERVAL_MS    15000
#define WM_APP_AUTH_HEARTBEAT_RESULT  (WM_APP + 110)
#define WM_APP_SERVERS_LOADED         (WM_APP + 111)

static const UINT g_wmKickSameAccount = ::RegisterWindowMessage(_T("KZ_BATCH_LOGIN_KICK_SAME_ACCOUNT_V1"));

namespace
{
    struct AuthHeartbeatTask
    {
        HWND    notifyHwnd;
        CString serverUrl;
        CString token;
    };

    struct AuthHeartbeatResult
    {
        bool            ok;
        ToolAuthSession session;
        CString         errMsg;
    };

    struct QueryServersTask
    {
        HWND    notifyHwnd;
        CString selectIp;
        int     selectPort;
    };

    struct QueryServersResult
    {
        bool                       ok;
        CString                    selectIp;
        std::vector<KzServerEntry> servers;
        CString                    errMsg;
    };

    enum ListColumnIndex
    {
        COL_INDEX = 0,
        COL_ACCOUNT,
        COL_PASSWORD,
        COL_ROLENAME,
        COL_ACTION,
        COL_SERVER,
        COL_STATUS,
        COL_REMARK
    };
}

CKzBatchLoginDlg::CKzBatchLoginDlg(CWnd* pParent)
    : CDialog(CKzBatchLoginDlg::IDD, pParent)
    , m_nextAccountId(1)
    , m_updatingList(false)
    , m_hHeartbeatThread(NULL)
    , m_heartbeatInFlight(false)
    , m_heartbeatNetFailCount(0)
    , m_hServerQueryThread(NULL)
    , m_serverQueryInFlight(false)
{
    m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
}

CKzBatchLoginDlg::~CKzBatchLoginDlg()
{
}

void CKzBatchLoginDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_LIST_ACCOUNTS, m_listAccounts);
    DDX_Control(pDX, IDC_COMBO_RUN_MODE, m_comboRunMode);
    DDX_Control(pDX, IDC_COMBO_SERVERS, m_comboServers);
    DDX_Control(pDX, IDC_EDIT_LOG, m_editLog);
}

BEGIN_MESSAGE_MAP(CKzBatchLoginDlg, CDialog)
    ON_WM_PAINT()
    ON_WM_QUERYDRAGICON()
    ON_WM_TIMER()
    ON_WM_CLOSE()
    ON_WM_DESTROY()

    ON_CBN_SELCHANGE(IDC_COMBO_RUN_MODE, &CKzBatchLoginDlg::OnCbnSelchangeComboRunMode)
    ON_BN_CLICKED(IDC_BTN_BROWSE_CLIENT, &CKzBatchLoginDlg::OnBnClickedBrowseClient)
    ON_CBN_SELCHANGE(IDC_COMBO_SERVERS, &CKzBatchLoginDlg::OnCbnSelchangeComboServers)
    ON_BN_CLICKED(IDC_BTN_SAVE_CONFIG, &CKzBatchLoginDlg::OnBnClickedSaveConfig)
    ON_BN_CLICKED(IDC_CHK_SHOW_PWD, &CKzBatchLoginDlg::OnBnClickedShowPwd)

    ON_BN_CLICKED(IDC_BTN_ADD, &CKzBatchLoginDlg::OnBnClickedAdd)
    ON_BN_CLICKED(IDC_BTN_EDIT, &CKzBatchLoginDlg::OnBnClickedEdit)
    ON_BN_CLICKED(IDC_BTN_ROLE_WORKFLOW, &CKzBatchLoginDlg::OnBnClickedRoleWorkflow)
    ON_BN_CLICKED(IDC_BTN_DELETE, &CKzBatchLoginDlg::OnBnClickedDelete)
    ON_BN_CLICKED(IDC_BTN_MOVE_UP, &CKzBatchLoginDlg::OnBnClickedMoveUp)
    ON_BN_CLICKED(IDC_BTN_MOVE_DOWN, &CKzBatchLoginDlg::OnBnClickedMoveDown)
    ON_BN_CLICKED(IDC_BTN_SELECT_ALL, &CKzBatchLoginDlg::OnBnClickedSelectAll)
    ON_BN_CLICKED(IDC_BTN_INVERT_SELECT, &CKzBatchLoginDlg::OnBnClickedInvertSelect)
    ON_BN_CLICKED(IDC_BTN_IMPORT, &CKzBatchLoginDlg::OnBnClickedImport)
    ON_BN_CLICKED(IDC_BTN_EXPORT, &CKzBatchLoginDlg::OnBnClickedExport)
    ON_NOTIFY(NM_DBLCLK, IDC_LIST_ACCOUNTS, &CKzBatchLoginDlg::OnNMDblclkListAccounts)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_LIST_ACCOUNTS, &CKzBatchLoginDlg::OnLvnItemchangedListAccounts)

    ON_BN_CLICKED(IDC_BTN_START_LOGIN, &CKzBatchLoginDlg::OnBnClickedStartLogin)
    ON_BN_CLICKED(IDC_BTN_STOP_LOGIN, &CKzBatchLoginDlg::OnBnClickedStopLogin)
    ON_BN_CLICKED(IDC_BTN_LOGOUT_ONE, &CKzBatchLoginDlg::OnBnClickedLogoutOne)
    ON_BN_CLICKED(IDC_BTN_RESET_STATUS, &CKzBatchLoginDlg::OnBnClickedResetStatus)
    ON_BN_CLICKED(IDC_BTN_CLEAR_LOG, &CKzBatchLoginDlg::OnBnClickedClearLog)

    ON_MESSAGE(WM_APP_ITEM_STATUS, &CKzBatchLoginDlg::OnAppItemStatus)
    ON_MESSAGE(WM_APP_LOG_MESSAGE, &CKzBatchLoginDlg::OnAppLogMessage)
    ON_MESSAGE(WM_APP_STATS_UPDATE, &CKzBatchLoginDlg::OnAppStatsUpdate)
    ON_MESSAGE(WM_APP_BATCH_FINISHED, &CKzBatchLoginDlg::OnAppBatchFinished)
    ON_MESSAGE(WM_APP_AUTH_HEARTBEAT_RESULT, &CKzBatchLoginDlg::OnAppAuthHeartbeatResult)
    ON_MESSAGE(WM_APP_SERVERS_LOADED, &CKzBatchLoginDlg::OnAppServersLoaded)
    ON_REGISTERED_MESSAGE(g_wmKickSameAccount, &CKzBatchLoginDlg::OnKickSameAccount)
END_MESSAGE_MAP()

BOOL CKzBatchLoginDlg::OnInitDialog()
{
    CDialog::OnInitDialog();

    SetIcon(m_hIcon, TRUE);
    SetIcon(m_hIcon, FALSE);

    InitAccountListCtrl();

    m_comboRunMode.ResetContent();
    m_comboRunMode.AddString(_T("启动客户端(自动进游戏)"));
    m_comboRunMode.AddString(_T("协议直连(无客户端)"));

    ConfigManager::LoadAppConfig(m_config);
    ApplyConfigToUI();

    ConfigManager::LoadAccounts(m_accounts);
    m_workflowStore.Load();
    m_nextAccountId = 1;
    for (size_t i = 0; i < m_accounts.size(); ++i)
    {
        if (m_accounts[i].id >= m_nextAccountId)
        {
            m_nextAccountId = m_accounts[i].id + 1;
        }
    }

    RefreshAccountList();

    m_scheduler.SetNotifyHwnd(GetSafeHwnd());
    SetRunningStateUI(false);

    UpdateTitleWithAuthInfo();
    if (m_authSession.authenticated)
    {
        CString authLog;
        authLog.Format(_T("授权验证通过：账号=%s，到期时间=%s，已累计使用=%s，剩余有效=%s"),
            static_cast<LPCTSTR>(m_authSession.username),
            static_cast<LPCTSTR>(m_authSession.expireAt.IsEmpty() ? _T("按累计时长计费") : m_authSession.expireAt),
            static_cast<LPCTSTR>(ToolAuthClient::FormatDuration(m_authSession.usedSeconds)),
            static_cast<LPCTSTR>(ToolAuthClient::FormatDuration(m_authSession.remainingSeconds)));
        AppendLog(authLog);

        // 立即通知本机上同账号的旧客户端窗口秒退，避免同机多开
        DWORD accHash = ComputeAccountHash(m_authSession.username);
        ::PostMessage(HWND_BROADCAST, g_wmKickSameAccount, static_cast<WPARAM>(accHash), static_cast<LPARAM>(::GetCurrentProcessId()));

        // 每 15 秒向 VPS 心跳校验一次：跨机器顶号/到期/禁用均在 15 秒内强制踢下线
        SetTimer(IDT_AUTH_HEARTBEAT, AUTH_HEARTBEAT_INTERVAL_MS, NULL);
    }

    // 界面显示时自动后台拉取区服列表，无需手动点击按钮
    StartQueryServersAsync();

    return TRUE;
}

void CKzBatchLoginDlg::OnOK()
{
    // 防止在输入框按回车误关闭主窗口
}

void CKzBatchLoginDlg::OnCancel()
{
    OnClose();
}

void CKzBatchLoginDlg::OnClose()
{
    if (m_scheduler.IsRunning())
    {
        if (AfxMessageBox(_T("当前仍有账号在线或正在登录，确定要断开全部角色并退出程序吗？"), MB_YESNO | MB_ICONQUESTION) != IDYES)
        {
            return;
        }
    }

    AppConfig cfg;
    if (CollectConfigFromUI(cfg))
    {
        m_config = cfg;
        ConfigManager::SaveAppConfig(m_config);
    }
    ConfigManager::SaveAccounts(m_accounts);
    m_workflowStore.Save();

    CDialog::EndDialog(IDCANCEL);
}

void CKzBatchLoginDlg::OnDestroy()
{
    KillTimer(IDT_AUTH_HEARTBEAT);
    if (m_hServerQueryThread != NULL)
    {
        ::WaitForSingleObject(m_hServerQueryThread, 3000);
        ::CloseHandle(m_hServerQueryThread);
        m_hServerQueryThread = NULL;
    }
    if (m_hHeartbeatThread != NULL)
    {
        ::WaitForSingleObject(m_hHeartbeatThread, 3000);
        ::CloseHandle(m_hHeartbeatThread);
        m_hHeartbeatThread = NULL;
    }
    if (m_authSession.authenticated && !m_authSession.token.IsEmpty())
    {
        ToolAuthClient::Logout(m_authSession.serverUrl, m_authSession.token);
        m_authSession.token.Empty();
    }
    m_scheduler.StopAndWait();
    DrainPendingAppMessages();
    CDialog::OnDestroy();
}

void CKzBatchLoginDlg::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent == IDT_AUTH_HEARTBEAT)
    {
        StartAuthHeartbeatAsync();
        return;
    }
    CDialog::OnTimer(nIDEvent);
}

void CKzBatchLoginDlg::UpdateTitleWithAuthInfo()
{
    if (!m_authSession.authenticated)
    {
        SetWindowText(_T("抗战英雄传 - 批量登录工具 (MFC)"));
        return;
    }

    CString title;
    title.Format(_T("抗战英雄传 - 批量登录工具 [用户:%s | 到期:%s | 剩余:%s]"),
        static_cast<LPCTSTR>(m_authSession.username),
        static_cast<LPCTSTR>(m_authSession.expireAt.IsEmpty() ? _T("按时长") : m_authSession.expireAt),
        static_cast<LPCTSTR>(ToolAuthClient::FormatDuration(m_authSession.remainingSeconds)));
    SetWindowText(title);
}

unsigned __stdcall CKzBatchLoginDlg::AuthHeartbeatThreadProc(void* pParam)
{
    AuthHeartbeatTask* pTask = reinterpret_cast<AuthHeartbeatTask*>(pParam);
    if (pTask == NULL)
    {
        return 0;
    }

    AuthHeartbeatResult* pRes = new AuthHeartbeatResult();
    pRes->session.serverUrl = pTask->serverUrl;
    pRes->session.token     = pTask->token;
    pRes->ok = ToolAuthClient::Heartbeat(pTask->serverUrl, pTask->token, pRes->session, pRes->errMsg);

    HWND hWnd = pTask->notifyHwnd;
    delete pTask;

    if (hWnd == NULL || !::IsWindow(hWnd) ||
        !::PostMessage(hWnd, WM_APP_AUTH_HEARTBEAT_RESULT, 0, reinterpret_cast<LPARAM>(pRes)))
    {
        delete pRes;
    }
    return 0;
}

unsigned __stdcall CKzBatchLoginDlg::QueryServersThreadProc(void* pParam)
{
    QueryServersTask* pTask = reinterpret_cast<QueryServersTask*>(pParam);
    if (pTask == NULL)
    {
        return 0;
    }

    QueryServersResult* pRes = new QueryServersResult();
    pRes->selectIp = pTask->selectIp;
    pRes->ok = KzProtocolClient::QueryGameServers(
        pTask->selectIp,
        pTask->selectPort,
        5000,
        pRes->servers,
        pRes->errMsg);

    HWND hWnd = pTask->notifyHwnd;
    delete pTask;

    if (hWnd == NULL || !::IsWindow(hWnd) ||
        !::PostMessage(hWnd, WM_APP_SERVERS_LOADED, 0, reinterpret_cast<LPARAM>(pRes)))
    {
        delete pRes;
    }
    return 0;
}

void CKzBatchLoginDlg::StartAuthHeartbeatAsync()
{
    if (!m_authSession.authenticated || m_authSession.token.IsEmpty() || m_heartbeatInFlight)
    {
        return;
    }

    if (m_hHeartbeatThread != NULL)
    {
        ::CloseHandle(m_hHeartbeatThread);
        m_hHeartbeatThread = NULL;
    }

    AuthHeartbeatTask* pTask = new AuthHeartbeatTask();
    pTask->notifyHwnd = GetSafeHwnd();
    pTask->serverUrl  = m_authSession.serverUrl;
    pTask->token      = m_authSession.token;

    unsigned tid = 0;
    m_heartbeatInFlight = true;
    m_hHeartbeatThread = reinterpret_cast<HANDLE>(
        _beginthreadex(NULL, 0, &CKzBatchLoginDlg::AuthHeartbeatThreadProc, pTask, 0, &tid));
    if (m_hHeartbeatThread == NULL)
    {
        m_heartbeatInFlight = false;
        delete pTask;
    }
}

void CKzBatchLoginDlg::StartQueryServersAsync()
{
    if (m_serverQueryInFlight)
    {
        return;
    }

    CollectConfigFromUI(m_config);
    if (m_config.selectServerIp.IsEmpty())
    {
        return;
    }

    if (m_hServerQueryThread != NULL)
    {
        ::CloseHandle(m_hServerQueryThread);
        m_hServerQueryThread = NULL;
    }

    SetDlgItemText(IDC_STATIC_PROGRESS, _T("正在自动加载区服列表..."));
    AppendLog(_T("正在自动获取区服列表..."));

    QueryServersTask* pTask = new QueryServersTask();
    pTask->notifyHwnd = GetSafeHwnd();
    pTask->selectIp   = m_config.selectServerIp;
    pTask->selectPort = m_config.selectServerPort;

    unsigned tid = 0;
    m_serverQueryInFlight = true;
    m_hServerQueryThread = reinterpret_cast<HANDLE>(
        _beginthreadex(NULL, 0, &CKzBatchLoginDlg::QueryServersThreadProc, pTask, 0, &tid));
    if (m_hServerQueryThread == NULL)
    {
        m_serverQueryInFlight = false;
        delete pTask;
    }
}

LRESULT CKzBatchLoginDlg::OnAppAuthHeartbeatResult(WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(wParam);
    m_heartbeatInFlight = false;

    AuthHeartbeatResult* pRes = reinterpret_cast<AuthHeartbeatResult*>(lParam);
    if (pRes == NULL)
    {
        return 0;
    }

    if (pRes->ok)
    {
        m_heartbeatNetFailCount = 0;
        m_authSession.expireAt         = pRes->session.expireAt;
        m_authSession.usedSeconds      = pRes->session.usedSeconds;
        m_authSession.remainingSeconds = pRes->session.remainingSeconds;
        m_authSession.serverTime       = pRes->session.serverTime;
        UpdateTitleWithAuthInfo();
        delete pRes;
        return 0;
    }

    CString code   = pRes->session.code;
    CString errMsg = pRes->errMsg;
    delete pRes;

    if (code == _T("EXPIRED") || code == _T("DISABLED") || code == _T("KICKED") || code == _T("INVALID_TOKEN"))
    {
        ForceExitForAuthFailure(errMsg);
        return 0;
    }

    ++m_heartbeatNetFailCount;
    // 前 2 次偶发网络抖动静默重试不刷屏，连续失败 3 次及以上才打印警告
    if (m_heartbeatNetFailCount >= 3)
    {
        CString warn;
        warn.Format(_T("[授权心跳警告 %d/10] %s"), m_heartbeatNetFailCount, static_cast<LPCTSTR>(errMsg));
        AppendLog(warn);
    }

    if (m_heartbeatNetFailCount >= 10)
    {
        ForceExitForAuthFailure(_T("连续多次无法连接授权验证服务器，为保证授权状态有效，程序将退出。"));
    }

    return 0;
}

DWORD CKzBatchLoginDlg::ComputeAccountHash(const CString& username)
{
    CString lower = username;
    lower.Trim();
    lower.MakeLower();
    DWORD hash = 2166136261u;
    for (int i = 0; i < lower.GetLength(); ++i)
    {
        hash ^= static_cast<DWORD>(lower[i]);
        hash *= 16777619u;
    }
    return hash;
}

void CKzBatchLoginDlg::ForceExitForAuthFailure(const CString& reason)
{
    if (!m_authSession.authenticated)
    {
        return;
    }
    KillTimer(IDT_AUTH_HEARTBEAT);
    m_authSession.authenticated = false;
    m_authSession.token.Empty();
    m_scheduler.StopAndWait();
    AfxMessageBox(_T("授权验证已失效，程序即将退出：\n") + reason, MB_ICONERROR);
    CDialog::EndDialog(IDCANCEL);
}

LRESULT CKzBatchLoginDlg::OnKickSameAccount(WPARAM wParam, LPARAM lParam)
{
    if (!m_authSession.authenticated)
    {
        return 0;
    }
    DWORD senderPid = static_cast<DWORD>(lParam);
    if (senderPid == ::GetCurrentProcessId())
    {
        return 0;
    }
    DWORD incomingHash = static_cast<DWORD>(wParam);
    if (incomingHash == ComputeAccountHash(m_authSession.username))
    {
        ForceExitForAuthFailure(_T("该账号已在新的客户端窗口登录，当前窗口已被挤下线。"));
    }
    return 0;
}

LRESULT CKzBatchLoginDlg::OnAppServersLoaded(WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(wParam);
    m_serverQueryInFlight = false;

    QueryServersResult* pRes = reinterpret_cast<QueryServersResult*>(lParam);
    if (pRes == NULL)
    {
        return 0;
    }

    if (!pRes->ok)
    {
        AppendLog(_T("自动获取区服列表失败：") + pRes->errMsg);
        SetDlgItemText(IDC_STATIC_PROGRESS, _T("获取区服列表失败，请检查网络连接。"));
        delete pRes;
        return 0;
    }

    // IP 和端口仅保存在内存中，界面只展示服务器名称
    m_serverList = pRes->servers;
    delete pRes;

    m_comboServers.ResetContent();
    int matchIndex = 0;
    for (size_t i = 0; i < m_serverList.size(); ++i)
    {
        m_comboServers.AddString(m_serverList[i].name);
        if (!m_config.gameServerName.IsEmpty() && m_serverList[i].name == m_config.gameServerName)
        {
            matchIndex = static_cast<int>(i);
        }
    }

    if (!m_serverList.empty())
    {
        m_comboServers.SetCurSel(matchIndex);
        OnCbnSelchangeComboServers();

        CString msg;
        msg.Format(_T("区服列表加载完成（共 %u 个），当前已选服务器：%s"),
            static_cast<unsigned int>(m_serverList.size()),
            static_cast<LPCTSTR>(m_config.gameServerName));
        AppendLog(msg);
        SetDlgItemText(IDC_STATIC_PROGRESS, _T("就绪：选择区服并勾选账号后点击“开始批量登录”。"));
    }

    return 0;
}

void CKzBatchLoginDlg::OnPaint()
{
    if (IsIconic())
    {
        CPaintDC dc(this);
        SendMessage(WM_ICONERASEBKGND, reinterpret_cast<WPARAM>(dc.GetSafeHdc()), 0);

        int cxIcon = GetSystemMetrics(SM_CXICON);
        int cyIcon = GetSystemMetrics(SM_CYICON);
        CRect rect;
        GetClientRect(&rect);
        int x = (rect.Width() - cxIcon + 1) / 2;
        int y = (rect.Height() - cyIcon + 1) / 2;
        dc.DrawIcon(x, y, m_hIcon);
    }
    else
    {
        CDialog::OnPaint();
    }
}

HCURSOR CKzBatchLoginDlg::OnQueryDragIcon()
{
    return static_cast<HCURSOR>(m_hIcon);
}

void CKzBatchLoginDlg::InitAccountListCtrl()
{
    m_listAccounts.SetExtendedStyle(
        LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_CHECKBOXES | LVS_EX_DOUBLEBUFFER);

    m_listAccounts.InsertColumn(COL_INDEX,    _T("序号"),             LVCFMT_LEFT, 48);
    m_listAccounts.InsertColumn(COL_ACCOUNT,  _T("账号"),             LVCFMT_LEFT, 96);
    m_listAccounts.InsertColumn(COL_PASSWORD, _T("密码"),             LVCFMT_LEFT, 68);
    m_listAccounts.InsertColumn(COL_ROLENAME, _T("角色名"),           LVCFMT_LEFT, 92);
    m_listAccounts.InsertColumn(COL_ACTION,   _T("角色流程摘要"),     LVCFMT_LEFT, 152);
    m_listAccounts.InsertColumn(COL_SERVER,   _T("目标服务器"),       LVCFMT_LEFT, 118);
    m_listAccounts.InsertColumn(COL_STATUS,   _T("登录状态"),         LVCFMT_LEFT, 156);
    m_listAccounts.InsertColumn(COL_REMARK,   _T("备注"),             LVCFMT_LEFT, 76);
}

void CKzBatchLoginDlg::ApplyConfigToUI()
{
    int modeSel = (m_config.runMode == RUN_MODE_PROTOCOL) ? 1 : 0;
    if (::IsWindow(m_comboRunMode.GetSafeHwnd()))
    {
        m_comboRunMode.SetCurSel(modeSel);
    }
    SetDlgItemText(IDC_EDIT_CLIENT_EXE, m_config.clientExePath);
    SetDlgItemText(IDC_EDIT_SERVER_NAME, m_config.gameServerName);
    SetDlgItemInt(IDC_EDIT_INTERVAL, m_config.loginIntervalMs, FALSE);
    SetDlgItemInt(IDC_EDIT_TIMEOUT, m_config.stepTimeoutMs, FALSE);

    CButton* pChkOnline = static_cast<CButton*>(GetDlgItem(IDC_CHK_KEEP_ONLINE));
    if (pChkOnline != NULL)
    {
        pChkOnline->SetCheck(m_config.keepOnline ? BST_CHECKED : BST_UNCHECKED);
    }

    CButton* pChkPwd = static_cast<CButton*>(GetDlgItem(IDC_CHK_SHOW_PWD));
    if (pChkPwd != NULL)
    {
        pChkPwd->SetCheck(m_config.showPassword ? BST_CHECKED : BST_UNCHECKED);
    }

    CButton* pChkAutoAct = static_cast<CButton*>(GetDlgItem(IDC_CHK_AUTO_ROLE_ACT));
    if (pChkAutoAct != NULL)
    {
        pChkAutoAct->SetCheck(m_config.autoRunRoleAction ? BST_CHECKED : BST_UNCHECKED);
    }

    UpdateRunModeUI();
}

void CKzBatchLoginDlg::UpdateRunModeUI()
{
    bool isClientMode = (m_config.runMode == RUN_MODE_CLIENT_GUI);
    bool isRunning = m_scheduler.IsRunning();

    CWnd* pEditExe = GetDlgItem(IDC_EDIT_CLIENT_EXE);
    if (pEditExe != NULL)
    {
        pEditExe->EnableWindow(isClientMode && !isRunning);
    }
    CWnd* pBtnBrowse = GetDlgItem(IDC_BTN_BROWSE_CLIENT);
    if (pBtnBrowse != NULL)
    {
        pBtnBrowse->EnableWindow(isClientMode && !isRunning);
    }

    CWnd* pChkAutoAct = GetDlgItem(IDC_CHK_AUTO_ROLE_ACT);
    if (pChkAutoAct != NULL)
    {
        pChkAutoAct->EnableWindow(isClientMode && !isRunning);
    }

    CWnd* pBtnWf = GetDlgItem(IDC_BTN_ROLE_WORKFLOW);
    if (pBtnWf != NULL)
    {
        pBtnWf->EnableWindow(isClientMode);
    }

    SetDlgItemText(IDC_CHK_KEEP_ONLINE, isClientMode ? _T("托管进程(可一键关闭)") : _T("保持在线(心跳)"));
    SetDlgItemText(IDC_BTN_START_LOGIN, isClientMode ? _T("批量启动客户端") : _T("开始批量登录"));
    SetDlgItemText(IDC_BTN_STOP_LOGIN,  isClientMode ? _T("全部关闭/停止") : _T("全部下线/停止"));
    SetDlgItemText(IDC_BTN_LOGOUT_ONE,  isClientMode ? _T("关闭选中") : _T("下线选中"));
}

bool CKzBatchLoginDlg::CollectConfigFromUI(AppConfig& outConfig)
{
    outConfig = m_config;

    int modeSel = ::IsWindow(m_comboRunMode.GetSafeHwnd()) ? m_comboRunMode.GetCurSel() : 0;
    outConfig.runMode = (modeSel == 1) ? RUN_MODE_PROTOCOL : RUN_MODE_CLIENT_GUI;

    GetDlgItemText(IDC_EDIT_CLIENT_EXE, outConfig.clientExePath);
    outConfig.clientExePath.Trim();

    // 选服 IP、端口与渠道均在程序内部维护，界面不暴露
    outConfig.selectServerIp   = DEFAULT_SELECT_SERVER_IP;
    outConfig.selectServerPort = DEFAULT_SELECT_SERVER_PORT;
    outConfig.plateName        = _T("官方");
    if (outConfig.gameServerPort <= 0 || outConfig.gameServerPort > 65535)
    {
        outConfig.gameServerPort = 10002;
    }

    BOOL bTrans = FALSE;
    int interval = static_cast<int>(GetDlgItemInt(IDC_EDIT_INTERVAL, &bTrans, FALSE));
    if (!bTrans || interval < 0) interval = 1500;
    outConfig.loginIntervalMs = interval;

    int timeout = static_cast<int>(GetDlgItemInt(IDC_EDIT_TIMEOUT, &bTrans, FALSE));
    if (!bTrans || timeout < 1000) timeout = 15000;
    outConfig.stepTimeoutMs = timeout;

    // 固定逐个依次轮转登录
    outConfig.maxConcurrency = 1;

    CButton* pChkOnline = static_cast<CButton*>(GetDlgItem(IDC_CHK_KEEP_ONLINE));
    outConfig.keepOnline = (pChkOnline != NULL && pChkOnline->GetCheck() == BST_CHECKED);

    CButton* pChkPwd = static_cast<CButton*>(GetDlgItem(IDC_CHK_SHOW_PWD));
    outConfig.showPassword = (pChkPwd != NULL && pChkPwd->GetCheck() == BST_CHECKED);

    CButton* pChkAutoAct = static_cast<CButton*>(GetDlgItem(IDC_CHK_AUTO_ROLE_ACT));
    outConfig.autoRunRoleAction = (pChkAutoAct != NULL && pChkAutoAct->GetCheck() == BST_CHECKED);

    return true;
}

void CKzBatchLoginDlg::RefreshAccountList(int selectIndex)
{
    m_updatingList = true;
    m_listAccounts.SetRedraw(FALSE);
    m_listAccounts.DeleteAllItems();

    for (size_t i = 0; i < m_accounts.size(); ++i)
    {
        CString strIdx;
        strIdx.Format(_T("%u"), static_cast<unsigned int>(i + 1));
        int row = m_listAccounts.InsertItem(static_cast<int>(i), strIdx);
        m_listAccounts.SetItemData(row, static_cast<DWORD_PTR>(m_accounts[i].id));
        UpdateAccountRow(row);
    }

    if (selectIndex >= 0 && selectIndex < m_listAccounts.GetItemCount())
    {
        m_listAccounts.SetItemState(selectIndex, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_listAccounts.EnsureVisible(selectIndex, FALSE);
    }

    m_listAccounts.SetRedraw(TRUE);
    m_listAccounts.Invalidate();
    m_updatingList = false;
}

void CKzBatchLoginDlg::UpdateAccountRow(int rowIndex)
{
    if (rowIndex < 0 || static_cast<size_t>(rowIndex) >= m_accounts.size())
    {
        return;
    }

    const AccountItem& item = m_accounts[rowIndex];
    bool prevUpdating = m_updatingList;
    m_updatingList = true;

    CString strIdx;
    strIdx.Format(_T("%d"), rowIndex + 1);
    m_listAccounts.SetItemText(rowIndex, COL_INDEX, strIdx);
    m_listAccounts.SetCheck(rowIndex, item.enabled ? TRUE : FALSE);
    m_listAccounts.SetItemText(rowIndex, COL_ACCOUNT, item.account);
    m_listAccounts.SetItemText(rowIndex, COL_PASSWORD, m_config.showPassword ? item.password : _T("******"));
    m_listAccounts.SetItemText(rowIndex, COL_ROLENAME, item.roleName);
    RoleWorkflow wf = m_workflowStore.GetWorkflow(RoleWorkflowStore::MakeRoleKey(item));
    m_listAccounts.SetItemText(rowIndex, COL_ACTION, RoleWorkflowStore::FormatSummary(wf));

    CString strServer = item.serverAddr.IsEmpty() ? _T("-") : item.serverAddr;
    m_listAccounts.SetItemText(rowIndex, COL_SERVER, strServer);

    CString strStatus = LoginStatusToText(item.status);
    if (!item.statusMessage.IsEmpty())
    {
        strStatus += _T(" - ") + item.statusMessage;
    }
    m_listAccounts.SetItemText(rowIndex, COL_STATUS, strStatus);
    m_listAccounts.SetItemText(rowIndex, COL_REMARK, item.remark);

    m_updatingList = prevUpdating;
}

int CKzBatchLoginDlg::FindAccountIndexById(int accountId) const
{
    for (size_t i = 0; i < m_accounts.size(); ++i)
    {
        if (m_accounts[i].id == accountId)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int CKzBatchLoginDlg::GetSelectedListIndex() const
{
    POSITION pos = m_listAccounts.GetFirstSelectedItemPosition();
    if (pos == NULL)
    {
        return -1;
    }
    return m_listAccounts.GetNextSelectedItem(pos);
}

void CKzBatchLoginDlg::SetRunningStateUI(bool isRunning)
{
    const UINT disableWhileRunning[] = {
        IDC_COMBO_RUN_MODE,
        IDC_EDIT_CLIENT_EXE,
        IDC_BTN_BROWSE_CLIENT,
        IDC_COMBO_SERVERS,
        IDC_EDIT_INTERVAL,
        IDC_EDIT_TIMEOUT,
        IDC_CHK_KEEP_ONLINE,
        IDC_BTN_ADD,
        IDC_BTN_EDIT,
        IDC_BTN_DELETE,
        IDC_BTN_MOVE_UP,
        IDC_BTN_MOVE_DOWN,
        IDC_BTN_SELECT_ALL,
        IDC_BTN_INVERT_SELECT,
        IDC_BTN_IMPORT,
        IDC_BTN_RESET_STATUS,
        IDC_BTN_START_LOGIN
    };

    for (size_t i = 0; i < _countof(disableWhileRunning); ++i)
    {
        CWnd* pWnd = GetDlgItem(disableWhileRunning[i]);
        if (pWnd != NULL)
        {
            pWnd->EnableWindow(!isRunning);
        }
    }

    CWnd* pStopBtn = GetDlgItem(IDC_BTN_STOP_LOGIN);
    if (pStopBtn != NULL)
    {
        pStopBtn->EnableWindow(isRunning);
    }

    CWnd* pLogoutOneBtn = GetDlgItem(IDC_BTN_LOGOUT_ONE);
    if (pLogoutOneBtn != NULL)
    {
        pLogoutOneBtn->EnableWindow(isRunning);
    }

    UpdateRunModeUI();
}

void CKzBatchLoginDlg::AppendLog(const CString& text)
{
    if (!::IsWindow(m_editLog.GetSafeHwnd()))
    {
        return;
    }

    SYSTEMTIME st;
    ::GetLocalTime(&st);

    CString line;
    line.Format(_T("[%02d:%02d:%02d] %s\r\n"), st.wHour, st.wMinute, st.wSecond, static_cast<LPCTSTR>(text));

    int textLen = m_editLog.GetWindowTextLength();
    if (textLen > 120000)
    {
        m_editLog.SetSel(0, textLen / 2);
        m_editLog.ReplaceSel(_T(""));
        textLen = m_editLog.GetWindowTextLength();
    }

    m_editLog.SetSel(textLen, textLen);
    m_editLog.ReplaceSel(line);
    m_editLog.SendMessage(EM_SCROLLCARET, 0, 0);
}

void CKzBatchLoginDlg::DrainPendingAppMessages()
{
    MSG msg;
    while (::PeekMessage(&msg, GetSafeHwnd(), WM_APP_ITEM_STATUS, WM_APP_SERVERS_LOADED, PM_REMOVE))
    {
        if (msg.message == WM_APP_ITEM_STATUS)
        {
            delete reinterpret_cast<ItemStatusNotify*>(msg.lParam);
        }
        else if (msg.message == WM_APP_LOG_MESSAGE)
        {
            delete reinterpret_cast<CString*>(msg.lParam);
        }
        else if (msg.message == WM_APP_BATCH_FINISHED || msg.message == WM_APP_STATS_UPDATE)
        {
            delete reinterpret_cast<BatchStatsNotify*>(msg.lParam);
        }
        else if (msg.message == WM_APP_AUTH_HEARTBEAT_RESULT)
        {
            delete reinterpret_cast<AuthHeartbeatResult*>(msg.lParam);
        }
        else if (msg.message == WM_APP_SERVERS_LOADED)
        {
            delete reinterpret_cast<QueryServersResult*>(msg.lParam);
        }
    }
}

int CKzBatchLoginDlg::AllocateAccountId()
{
    return m_nextAccountId++;
}

void CKzBatchLoginDlg::OnCbnSelchangeComboRunMode()
{
    int sel = m_comboRunMode.GetCurSel();
    m_config.runMode = (sel == 1) ? RUN_MODE_PROTOCOL : RUN_MODE_CLIENT_GUI;
    UpdateRunModeUI();
}

void CKzBatchLoginDlg::OnBnClickedBrowseClient()
{
    CFileDialog fileDlg(TRUE, _T("exe"), _T("ClientGUI_r.exe"),
        OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
        _T("游戏客户端程序 (ClientGUI_r.exe;*.exe)|ClientGUI_r.exe;*.exe|所有文件 (*.*)|*.*||"), this);
    if (fileDlg.DoModal() != IDOK)
    {
        return;
    }

    m_config.clientExePath = fileDlg.GetPathName();
    SetDlgItemText(IDC_EDIT_CLIENT_EXE, m_config.clientExePath);
    ConfigManager::SaveAppConfig(m_config);
    AppendLog(_T("已选择客户端路径：") + m_config.clientExePath);
}

void CKzBatchLoginDlg::OnCbnSelchangeComboServers()
{
    int sel = m_comboServers.GetCurSel();
    if (sel < 0 || static_cast<size_t>(sel) >= m_serverList.size())
    {
        return;
    }

    // 真实 IP 和端口仅保存在内存 m_config 中，界面文本框只显示服务器名
    const KzServerEntry& srv = m_serverList[sel];
    m_config.gameServerName = srv.name;
    m_config.gameServerIp   = srv.ip;
    m_config.gameServerPort = srv.gamePort;
    SetDlgItemText(IDC_EDIT_SERVER_NAME, srv.name);
}

void CKzBatchLoginDlg::OnBnClickedSaveConfig()
{
    CollectConfigFromUI(m_config);
    ApplyConfigToUI();
    bool ok1 = ConfigManager::SaveAppConfig(m_config);
    bool ok2 = ConfigManager::SaveAccounts(m_accounts);
    bool ok3 = m_workflowStore.Save();
    if (ok1 && ok2 && ok3)
    {
        AppendLog(_T("配置、账号列表与角色流程已保存。"));
        SetDlgItemText(IDC_STATIC_PROGRESS, _T("配置、账号与流程已保存。"));
    }
    else
    {
        AfxMessageBox(_T("保存配置文件失败，请检查程序目录写入权限。"), MB_ICONERROR);
    }
}

void CKzBatchLoginDlg::OnBnClickedShowPwd()
{
    CButton* pChkPwd = static_cast<CButton*>(GetDlgItem(IDC_CHK_SHOW_PWD));
    m_config.showPassword = (pChkPwd != NULL && pChkPwd->GetCheck() == BST_CHECKED);

    for (int i = 0; i < m_listAccounts.GetItemCount(); ++i)
    {
        UpdateAccountRow(i);
    }
}

void CKzBatchLoginDlg::OnBnClickedRoleWorkflow()
{
    int idx = GetSelectedListIndex();
    if (idx < 0 || static_cast<size_t>(idx) >= m_accounts.size())
    {
        AfxMessageBox(_T("请先在账号列表中选中要配置流程的角色行。"), MB_ICONINFORMATION);
        return;
    }

    const AccountItem& acc = m_accounts[idx];
    CString roleKey = RoleWorkflowStore::MakeRoleKey(acc);
    RoleWorkflow currentWf = m_workflowStore.GetWorkflow(roleKey);

    std::vector<CString> otherCheckedKeys;
    std::vector<int> otherCheckedIndices;
    for (size_t i = 0; i < m_accounts.size(); ++i)
    {
        if (static_cast<int>(i) != idx && m_accounts[i].enabled)
        {
            otherCheckedKeys.push_back(RoleWorkflowStore::MakeRoleKey(m_accounts[i]));
            otherCheckedIndices.push_back(static_cast<int>(i));
        }
    }

    CRoleWorkflowDlg dlg(this);
    dlg.InitContext(acc, currentWf, &m_scheduler, !otherCheckedKeys.empty());
    if (dlg.DoModal() != IDOK)
    {
        return;
    }

    RoleWorkflow updated = dlg.GetResultWorkflow();
    m_workflowStore.SetWorkflow(updated);
    m_scheduler.UpdateSessionWorkflow(acc.id, updated);
    UpdateAccountRow(idx);

    if (dlg.ShouldCopyToChecked() && !otherCheckedKeys.empty())
    {
        int copied = m_workflowStore.CopyWorkflowToTargets(roleKey, otherCheckedKeys);
        for (size_t i = 0; i < otherCheckedIndices.size(); ++i)
        {
            int targetIdx = otherCheckedIndices[i];
            RoleWorkflow targetWf = m_workflowStore.GetWorkflow(otherCheckedKeys[i]);
            m_scheduler.UpdateSessionWorkflow(m_accounts[targetIdx].id, targetWf);
            UpdateAccountRow(targetIdx);
        }
        CString copyLog;
        copyLog.Format(_T("已保存角色[%s]的流程并复制套用到其他 %d 个已勾选角色。"),
            static_cast<LPCTSTR>(acc.roleName.IsEmpty() ? acc.account : acc.roleName),
            copied);
        AppendLog(copyLog);
    }
    else
    {
        CString saveLog;
        saveLog.Format(_T("已保存角色[%s]的流程配置：%s"),
            static_cast<LPCTSTR>(acc.roleName.IsEmpty() ? acc.account : acc.roleName),
            static_cast<LPCTSTR>(RoleWorkflowStore::FormatSummary(updated)));
        AppendLog(saveLog);
    }

    m_workflowStore.Save();
}

void CKzBatchLoginDlg::OnBnClickedAdd()
{
    CAccountEditDlg dlg(this);
    AccountItem newItem;
    newItem.enabled = true;
    dlg.SetEditMode(false, newItem);

    if (dlg.DoModal() == IDOK)
    {
        AccountItem added = dlg.GetResult();
        added.id = AllocateAccountId();
        m_accounts.push_back(added);
        RefreshAccountList(static_cast<int>(m_accounts.size()) - 1);
        ConfigManager::SaveAccounts(m_accounts);

        CString msg;
        msg.Format(_T("已添加账号：%s（角色：%s）"),
            static_cast<LPCTSTR>(added.account),
            static_cast<LPCTSTR>(added.roleName));
        AppendLog(msg);
    }
}

void CKzBatchLoginDlg::OnBnClickedEdit()
{
    if (m_scheduler.IsRunning())
    {
        return;
    }

    int idx = GetSelectedListIndex();
    if (idx < 0 || static_cast<size_t>(idx) >= m_accounts.size())
    {
        AfxMessageBox(_T("请先选中要编辑的账号行。"), MB_ICONINFORMATION);
        return;
    }

    CAccountEditDlg dlg(this);
    dlg.SetEditMode(true, m_accounts[idx]);
    if (dlg.DoModal() == IDOK)
    {
        AccountItem edited = dlg.GetResult();
        edited.id            = m_accounts[idx].id;
        edited.linkId        = m_accounts[idx].linkId;
        edited.serverAddr    = m_accounts[idx].serverAddr;
        edited.status        = m_accounts[idx].status;
        edited.statusMessage = m_accounts[idx].statusMessage;
        m_accounts[idx]      = edited;

        UpdateAccountRow(idx);
        ConfigManager::SaveAccounts(m_accounts);
    }
}

void CKzBatchLoginDlg::OnBnClickedDelete()
{
    int idx = GetSelectedListIndex();
    if (idx < 0 || static_cast<size_t>(idx) >= m_accounts.size())
    {
        AfxMessageBox(_T("请先选中要删除的账号行。"), MB_ICONINFORMATION);
        return;
    }

    CString prompt;
    prompt.Format(_T("确定删除账号 \"%s\"（角色：%s）吗？"),
        static_cast<LPCTSTR>(m_accounts[idx].account),
        static_cast<LPCTSTR>(m_accounts[idx].roleName));
    if (AfxMessageBox(prompt, MB_YESNO | MB_ICONQUESTION) != IDYES)
    {
        return;
    }

    m_accounts.erase(m_accounts.begin() + idx);
    int nextSel = (idx < static_cast<int>(m_accounts.size())) ? idx : static_cast<int>(m_accounts.size()) - 1;
    RefreshAccountList(nextSel);
    ConfigManager::SaveAccounts(m_accounts);
}

void CKzBatchLoginDlg::OnBnClickedMoveUp()
{
    int idx = GetSelectedListIndex();
    if (idx <= 0 || static_cast<size_t>(idx) >= m_accounts.size())
    {
        return;
    }

    AccountItem tmp = m_accounts[idx - 1];
    m_accounts[idx - 1] = m_accounts[idx];
    m_accounts[idx] = tmp;

    RefreshAccountList(idx - 1);
    ConfigManager::SaveAccounts(m_accounts);
}

void CKzBatchLoginDlg::OnBnClickedMoveDown()
{
    int idx = GetSelectedListIndex();
    if (idx < 0 || static_cast<size_t>(idx + 1) >= m_accounts.size())
    {
        return;
    }

    AccountItem tmp = m_accounts[idx + 1];
    m_accounts[idx + 1] = m_accounts[idx];
    m_accounts[idx] = tmp;

    RefreshAccountList(idx + 1);
    ConfigManager::SaveAccounts(m_accounts);
}

void CKzBatchLoginDlg::OnBnClickedSelectAll()
{
    for (size_t i = 0; i < m_accounts.size(); ++i)
    {
        m_accounts[i].enabled = true;
    }
    RefreshAccountList(GetSelectedListIndex());
}

void CKzBatchLoginDlg::OnBnClickedInvertSelect()
{
    for (size_t i = 0; i < m_accounts.size(); ++i)
    {
        m_accounts[i].enabled = !m_accounts[i].enabled;
    }
    RefreshAccountList(GetSelectedListIndex());
}

void CKzBatchLoginDlg::OnBnClickedImport()
{
    CFileDialog fileDlg(TRUE, _T("csv"), NULL, OFN_FILEMUSTEXIST | OFN_HIDEREADONLY,
        _T("账号列表文件 (*.csv;*.txt)|*.csv;*.txt|所有文件 (*.*)|*.*||"), this);
    if (fileDlg.DoModal() != IDOK)
    {
        return;
    }

    int addedCount = 0;
    if (ConfigManager::ImportAccountsFromText(fileDlg.GetPathName(), m_accounts, addedCount, m_nextAccountId))
    {
        RefreshAccountList();
        ConfigManager::SaveAccounts(m_accounts);

        CString msg;
        msg.Format(_T("成功从 %s 导入 %d 条账号记录。"),
            static_cast<LPCTSTR>(fileDlg.GetFileName()), addedCount);
        AppendLog(msg);
    }
    else
    {
        AfxMessageBox(_T("导入文件失败，请确认文件格式为：账号,密码,角色名[,备注]"), MB_ICONERROR);
    }
}

void CKzBatchLoginDlg::OnBnClickedExport()
{
    CFileDialog fileDlg(FALSE, _T("csv"), _T("accounts_export.csv"),
        OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY,
        _T("CSV 文件 (*.csv)|*.csv|文本文件 (*.txt)|*.txt||"), this);
    if (fileDlg.DoModal() != IDOK)
    {
        return;
    }

    if (ConfigManager::ExportAccountsToText(fileDlg.GetPathName(), m_accounts))
    {
        CString msg;
        msg.Format(_T("已导出 %u 条账号记录到 %s。"),
            static_cast<unsigned int>(m_accounts.size()),
            static_cast<LPCTSTR>(fileDlg.GetPathName()));
        AppendLog(msg);
    }
    else
    {
        AfxMessageBox(_T("导出文件失败。"), MB_ICONERROR);
    }
}

void CKzBatchLoginDlg::OnNMDblclkListAccounts(NMHDR* pNMHDR, LRESULT* pResult)
{
    UNREFERENCED_PARAMETER(pNMHDR);
    if (!m_scheduler.IsRunning())
    {
        int idx = GetSelectedListIndex();
        if (idx >= 0)
        {
            OnBnClickedEdit();
        }
    }
    *pResult = 0;
}

void CKzBatchLoginDlg::OnLvnItemchangedListAccounts(NMHDR* pNMHDR, LRESULT* pResult)
{
    LPNMLISTVIEW pNMLV = reinterpret_cast<LPNMLISTVIEW>(pNMHDR);
    if (!m_updatingList && pNMLV != NULL && (pNMLV->uChanged & LVIF_STATE))
    {
        UINT oldCheck = (pNMLV->uOldState & LVIS_STATEIMAGEMASK);
        UINT newCheck = (pNMLV->uNewState & LVIS_STATEIMAGEMASK);
        if (oldCheck != 0 && newCheck != 0 && oldCheck != newCheck)
        {
            int idx = pNMLV->iItem;
            if (idx >= 0 && static_cast<size_t>(idx) < m_accounts.size())
            {
                m_accounts[idx].enabled = (m_listAccounts.GetCheck(idx) != FALSE);
            }
        }
    }
    *pResult = 0;
}

void CKzBatchLoginDlg::OnBnClickedStartLogin()
{
    // 启动游戏批量登录前立即向 VPS 校验一次会话令牌，防止已被顶号的旧窗口抢点登录
    if (m_authSession.authenticated && !m_authSession.token.IsEmpty())
    {
        ToolAuthSession checkSession = m_authSession;
        CString authErr;
        if (!ToolAuthClient::Heartbeat(m_authSession.serverUrl, m_authSession.token, checkSession, authErr))
        {
            if (checkSession.code == _T("EXPIRED") || checkSession.code == _T("DISABLED") ||
                checkSession.code == _T("KICKED") || checkSession.code == _T("INVALID_TOKEN"))
            {
                ForceExitForAuthFailure(authErr);
                return;
            }
        }
        else
        {
            m_authSession.expireAt         = checkSession.expireAt;
            m_authSession.usedSeconds      = checkSession.usedSeconds;
            m_authSession.remainingSeconds = checkSession.remainingSeconds;
            UpdateTitleWithAuthInfo();
        }
    }

    CollectConfigFromUI(m_config);
    ApplyConfigToUI();
    ConfigManager::SaveAppConfig(m_config);
    ConfigManager::SaveAccounts(m_accounts);

    if (m_config.runMode == RUN_MODE_CLIENT_GUI)
    {
        if (m_config.clientExePath.IsEmpty() || ::GetFileAttributes(m_config.clientExePath) == INVALID_FILE_ATTRIBUTES)
        {
            AfxMessageBox(_T("请先点击“浏览客户端...”选择游戏的 ClientGUI_r.exe 文件。"), MB_ICONWARNING);
            return;
        }
    }
    else
    {
        if (m_config.gameServerIp.IsEmpty())
        {
            AfxMessageBox(_T("区服列表尚未加载完成或未选择目标服务器，请稍候重试。"), MB_ICONWARNING);
            return;
        }
    }

    CString serverLabel = m_config.gameServerName.IsEmpty() ? _T("目标服务器") : m_config.gameServerName;
    std::vector<AccountItem> selectedAccounts;
    for (size_t i = 0; i < m_accounts.size(); ++i)
    {
        if (m_accounts[i].enabled)
        {
            m_accounts[i].linkId        = 0;
            m_accounts[i].serverAddr    = serverLabel;
            m_accounts[i].status        = LOGIN_STATUS_CONNECTING;
            m_accounts[i].statusMessage = _T("排队中");
            UpdateAccountRow(static_cast<int>(i));
            selectedAccounts.push_back(m_accounts[i]);
        }
    }

    if (selectedAccounts.empty())
    {
        AfxMessageBox(_T("请先勾选至少一个要登录的账号。"), MB_ICONWARNING);
        return;
    }

    if (m_config.runMode == RUN_MODE_CLIENT_GUI && selectedAccounts.size() > 50)
    {
        CString warn;
        warn.Format(_T("游戏客户端原生单机多开上限为 50 个，当前已勾选 %u 个账号，超过 50 个的部分可能无法启动，是否继续？"),
            static_cast<unsigned int>(selectedAccounts.size()));
        if (AfxMessageBox(warn, MB_YESNO | MB_ICONQUESTION) != IDYES)
        {
            OnBnClickedResetStatus();
            return;
        }
    }

    CString errMsg;
    if (!m_scheduler.StartBatch(selectedAccounts, m_config, m_workflowStore, errMsg))
    {
        AfxMessageBox(errMsg, MB_ICONERROR);
        OnBnClickedResetStatus();
        return;
    }

    SetRunningStateUI(true);
    CString status;
    status.Format(_T("正在批量登录 %u 个角色 -> [%s] ..."),
        static_cast<unsigned int>(selectedAccounts.size()),
        static_cast<LPCTSTR>(serverLabel));
    SetDlgItemText(IDC_STATIC_PROGRESS, status);
}

void CKzBatchLoginDlg::OnBnClickedStopLogin()
{
    m_scheduler.RequestStop();
    SetDlgItemText(IDC_STATIC_PROGRESS, _T("正在断开所有在线角色，请稍候..."));
}

void CKzBatchLoginDlg::OnBnClickedLogoutOne()
{
    if (!m_scheduler.IsRunning())
    {
        return;
    }

    int idx = GetSelectedListIndex();
    if (idx < 0 || static_cast<size_t>(idx) >= m_accounts.size())
    {
        AfxMessageBox(_T("请先选中一个在线账号行。"), MB_ICONINFORMATION);
        return;
    }

    if (!m_scheduler.LogoutSingleAccount(m_accounts[idx].id))
    {
        AfxMessageBox(_T("该账号不在当前运行会话中。"), MB_ICONINFORMATION);
    }
}

void CKzBatchLoginDlg::OnBnClickedResetStatus()
{
    if (m_scheduler.IsRunning())
    {
        return;
    }

    for (size_t i = 0; i < m_accounts.size(); ++i)
    {
        m_accounts[i].linkId = 0;
        m_accounts[i].serverAddr.Empty();
        m_accounts[i].status = LOGIN_STATUS_IDLE;
        m_accounts[i].statusMessage.Empty();
        UpdateAccountRow(static_cast<int>(i));
    }

    SetDlgItemText(IDC_STATIC_PROGRESS, _T("状态已重置，可随时重新发起批量登录。"));
}

void CKzBatchLoginDlg::OnBnClickedClearLog()
{
    m_editLog.SetWindowText(_T(""));
}

LRESULT CKzBatchLoginDlg::OnAppItemStatus(WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(wParam);
    ItemStatusNotify* pNotify = reinterpret_cast<ItemStatusNotify*>(lParam);
    if (pNotify == NULL)
    {
        return 0;
    }

    int idx = FindAccountIndexById(pNotify->accountId);
    if (idx >= 0 && static_cast<size_t>(idx) < m_accounts.size())
    {
        m_accounts[idx].status = pNotify->status;
        if (pNotify->linkId > 0)
        {
            m_accounts[idx].linkId = pNotify->linkId;
        }
        if (!pNotify->serverAddr.IsEmpty())
        {
            m_accounts[idx].serverAddr = pNotify->serverAddr;
        }
        m_accounts[idx].statusMessage = pNotify->detail;
        UpdateAccountRow(idx);
    }

    delete pNotify;
    return 0;
}

LRESULT CKzBatchLoginDlg::OnAppLogMessage(WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(wParam);
    CString* pMsg = reinterpret_cast<CString*>(lParam);
    if (pMsg != NULL)
    {
        AppendLog(*pMsg);
        delete pMsg;
    }
    return 0;
}

LRESULT CKzBatchLoginDlg::OnAppStatsUpdate(WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(wParam);
    BatchStatsNotify* pStats = reinterpret_cast<BatchStatsNotify*>(lParam);
    if (pStats != NULL)
    {
        CString text;
        text.Format(_T("总计 %d | 在线 %d | 成功 %d | 失败 %d | 下线 %d"),
            pStats->totalCount,
            pStats->onlineCount,
            pStats->successCount,
            pStats->failedCount,
            pStats->offlineCount);
        SetDlgItemText(IDC_STATIC_PROGRESS, text);
        delete pStats;
    }
    return 0;
}

LRESULT CKzBatchLoginDlg::OnAppBatchFinished(WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(wParam);
    BatchStatsNotify* pStats = reinterpret_cast<BatchStatsNotify*>(lParam);

    SetRunningStateUI(false);

    if (pStats != NULL)
    {
        CString summaryText;
        summaryText.Format(_T("全部结束：总计 %d | 成功 %d | 失败 %d | 下线 %d"),
            pStats->totalCount,
            pStats->successCount,
            pStats->failedCount,
            pStats->offlineCount);
        SetDlgItemText(IDC_STATIC_PROGRESS, summaryText);
        delete pStats;
    }
    else
    {
        SetDlgItemText(IDC_STATIC_PROGRESS, _T("批量登录会话已全部结束。"));
    }

    return 0;
}
