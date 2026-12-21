#include "stdafx.h"
#include "KzBatchLogin.h"
#include "KzBatchLoginDlg.h"
#include "AccountEditDlg.h"
#include "ConfigManager.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace
{
    enum ListColumnIndex
    {
        COL_INDEX = 0,
        COL_ACCOUNT,
        COL_PASSWORD,
        COL_ROLENAME,
        COL_SERVER,
        COL_STATUS,
        COL_REMARK
    };
}

CKzBatchLoginDlg::CKzBatchLoginDlg(CWnd* pParent)
    : CDialog(CKzBatchLoginDlg::IDD, pParent)
    , m_nextAccountId(1)
    , m_updatingList(false)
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
    DDX_Control(pDX, IDC_COMBO_SERVERS, m_comboServers);
    DDX_Control(pDX, IDC_EDIT_LOG, m_editLog);
}

BEGIN_MESSAGE_MAP(CKzBatchLoginDlg, CDialog)
    ON_WM_PAINT()
    ON_WM_QUERYDRAGICON()
    ON_WM_CLOSE()
    ON_WM_DESTROY()

    ON_BN_CLICKED(IDC_BTN_QUERY_SERVERS, &CKzBatchLoginDlg::OnBnClickedQueryServers)
    ON_CBN_SELCHANGE(IDC_COMBO_SERVERS, &CKzBatchLoginDlg::OnCbnSelchangeComboServers)
    ON_BN_CLICKED(IDC_BTN_SAVE_CONFIG, &CKzBatchLoginDlg::OnBnClickedSaveConfig)
    ON_BN_CLICKED(IDC_CHK_SHOW_PWD, &CKzBatchLoginDlg::OnBnClickedShowPwd)

    ON_BN_CLICKED(IDC_BTN_ADD, &CKzBatchLoginDlg::OnBnClickedAdd)
    ON_BN_CLICKED(IDC_BTN_EDIT, &CKzBatchLoginDlg::OnBnClickedEdit)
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
END_MESSAGE_MAP()

BOOL CKzBatchLoginDlg::OnInitDialog()
{
    CDialog::OnInitDialog();

    SetIcon(m_hIcon, TRUE);
    SetIcon(m_hIcon, FALSE);

    InitAccountListCtrl();

    ConfigManager::LoadAppConfig(m_config);
    ApplyConfigToUI();

    ConfigManager::LoadAccounts(m_accounts);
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

    AppendLog(_T("已启用《抗战》原生 TCP 协议直连模式（加密握手 + QueryID + Login + QueryAccountChar + SelectChar + EnterGame + 心跳保活）。"));
    AppendLog(_T("提示：可先点“获取区服”从选服服务器自动拉取游戏服 IP/端口，或直接填写游戏服 IP/端口后点击“开始批量登录”。"));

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

    CDialog::EndDialog(IDCANCEL);
}

void CKzBatchLoginDlg::OnDestroy()
{
    m_scheduler.StopAndWait();
    DrainPendingAppMessages();
    CDialog::OnDestroy();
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

    m_listAccounts.InsertColumn(COL_INDEX,    _T("序号"),           LVCFMT_LEFT, 52);
    m_listAccounts.InsertColumn(COL_ACCOUNT,  _T("账号"),           LVCFMT_LEFT, 108);
    m_listAccounts.InsertColumn(COL_PASSWORD, _T("密码"),           LVCFMT_LEFT, 86);
    m_listAccounts.InsertColumn(COL_ROLENAME, _T("角色名"),         LVCFMT_LEFT, 105);
    m_listAccounts.InsertColumn(COL_SERVER,   _T("目标服 / LinkID"), LVCFMT_LEFT, 138);
    m_listAccounts.InsertColumn(COL_STATUS,   _T("登录状态"),       LVCFMT_LEFT, 160);
    m_listAccounts.InsertColumn(COL_REMARK,   _T("备注"),           LVCFMT_LEFT, 88);
}

void CKzBatchLoginDlg::ApplyConfigToUI()
{
    SetDlgItemText(IDC_EDIT_SELECT_IP, m_config.selectServerIp);
    SetDlgItemInt(IDC_EDIT_SELECT_PORT, m_config.selectServerPort, FALSE);
    SetDlgItemText(IDC_EDIT_GAME_IP, m_config.gameServerIp);
    SetDlgItemInt(IDC_EDIT_GAME_PORT, m_config.gameServerPort, FALSE);
    SetDlgItemText(IDC_EDIT_PLATE, m_config.plateName);
    SetDlgItemInt(IDC_EDIT_INTERVAL, m_config.loginIntervalMs, FALSE);
    SetDlgItemInt(IDC_EDIT_TIMEOUT, m_config.stepTimeoutMs, FALSE);
    SetDlgItemInt(IDC_EDIT_CONCURRENCY, m_config.maxConcurrency, FALSE);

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
}

bool CKzBatchLoginDlg::CollectConfigFromUI(AppConfig& outConfig)
{
    outConfig = m_config;

    GetDlgItemText(IDC_EDIT_SELECT_IP, outConfig.selectServerIp);
    GetDlgItemText(IDC_EDIT_GAME_IP, outConfig.gameServerIp);
    GetDlgItemText(IDC_EDIT_PLATE, outConfig.plateName);
    outConfig.selectServerIp.Trim();
    outConfig.gameServerIp.Trim();
    outConfig.plateName.Trim();
    if (outConfig.plateName.IsEmpty())
    {
        outConfig.plateName = _T("官方");
    }

    BOOL bTrans = FALSE;
    int selPort = static_cast<int>(GetDlgItemInt(IDC_EDIT_SELECT_PORT, &bTrans, FALSE));
    if (!bTrans || selPort <= 0 || selPort > 65535) selPort = 10003;
    outConfig.selectServerPort = selPort;

    int gamePort = static_cast<int>(GetDlgItemInt(IDC_EDIT_GAME_PORT, &bTrans, FALSE));
    if (!bTrans || gamePort <= 0 || gamePort > 65535) gamePort = 10002;
    outConfig.gameServerPort = gamePort;

    int interval = static_cast<int>(GetDlgItemInt(IDC_EDIT_INTERVAL, &bTrans, FALSE));
    if (!bTrans || interval < 0) interval = 1500;
    outConfig.loginIntervalMs = interval;

    int timeout = static_cast<int>(GetDlgItemInt(IDC_EDIT_TIMEOUT, &bTrans, FALSE));
    if (!bTrans || timeout < 1000) timeout = 15000;
    outConfig.stepTimeoutMs = timeout;

    int concurrency = static_cast<int>(GetDlgItemInt(IDC_EDIT_CONCURRENCY, &bTrans, FALSE));
    if (!bTrans || concurrency < 1) concurrency = 1;
    if (concurrency > 32) concurrency = 32;
    outConfig.maxConcurrency = concurrency;

    CButton* pChkOnline = static_cast<CButton*>(GetDlgItem(IDC_CHK_KEEP_ONLINE));
    outConfig.keepOnline = (pChkOnline != NULL && pChkOnline->GetCheck() == BST_CHECKED);

    CButton* pChkPwd = static_cast<CButton*>(GetDlgItem(IDC_CHK_SHOW_PWD));
    outConfig.showPassword = (pChkPwd != NULL && pChkPwd->GetCheck() == BST_CHECKED);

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

    CString strServer = _T("-");
    if (!item.serverAddr.IsEmpty())
    {
        if (item.linkId > 0)
        {
            strServer.Format(_T("%s (ID:%d)"), static_cast<LPCTSTR>(item.serverAddr), item.linkId);
        }
        else
        {
            strServer = item.serverAddr;
        }
    }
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
        IDC_EDIT_SELECT_IP,
        IDC_EDIT_SELECT_PORT,
        IDC_BTN_QUERY_SERVERS,
        IDC_COMBO_SERVERS,
        IDC_EDIT_GAME_IP,
        IDC_EDIT_GAME_PORT,
        IDC_EDIT_PLATE,
        IDC_EDIT_INTERVAL,
        IDC_EDIT_TIMEOUT,
        IDC_EDIT_CONCURRENCY,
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
    while (::PeekMessage(&msg, GetSafeHwnd(), WM_APP_ITEM_STATUS, WM_APP_STATS_UPDATE, PM_REMOVE))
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
    }
}

int CKzBatchLoginDlg::AllocateAccountId()
{
    return m_nextAccountId++;
}

void CKzBatchLoginDlg::OnBnClickedQueryServers()
{
    CollectConfigFromUI(m_config);
    CWaitCursor wait;

    CString logMsg;
    logMsg.Format(_T("正在连接选服服务器 %s:%d 获取游戏区服列表..."),
        static_cast<LPCTSTR>(m_config.selectServerIp), m_config.selectServerPort);
    AppendLog(logMsg);

    std::vector<KzServerEntry> servers;
    CString errMsg;
    if (!KzProtocolClient::QueryGameServers(
            m_config.selectServerIp,
            m_config.selectServerPort,
            5000,
            servers,
            errMsg))
    {
        AppendLog(_T("获取区服列表失败：") + errMsg);
        AfxMessageBox(_T("获取区服列表失败：\n") + errMsg, MB_ICONWARNING);
        return;
    }

    m_serverList = servers;
    m_comboServers.ResetContent();
    for (size_t i = 0; i < m_serverList.size(); ++i)
    {
        const KzServerEntry& srv = m_serverList[i];
        CString label;
        label.Format(_T("%s (%s:%d)"),
            static_cast<LPCTSTR>(srv.name),
            static_cast<LPCTSTR>(srv.ip),
            srv.gamePort);
        m_comboServers.AddString(label);

        CString itemLog;
        itemLog.Format(_T("  [区服%u] %s  IP=%s  Port=%d  Version=%s"),
            static_cast<unsigned int>(i + 1),
            static_cast<LPCTSTR>(srv.name),
            static_cast<LPCTSTR>(srv.ip),
            srv.gamePort,
            static_cast<LPCTSTR>(srv.version));
        AppendLog(itemLog);
    }

    if (!m_serverList.empty())
    {
        m_comboServers.SetCurSel(0);
        OnCbnSelchangeComboServers();
    }

    logMsg.Format(_T("区服列表获取成功，共发现 %u 个游戏服，已自动填入第一个区服地址。"),
        static_cast<unsigned int>(m_serverList.size()));
    AppendLog(logMsg);
}

void CKzBatchLoginDlg::OnCbnSelchangeComboServers()
{
    int sel = m_comboServers.GetCurSel();
    if (sel < 0 || static_cast<size_t>(sel) >= m_serverList.size())
    {
        return;
    }

    const KzServerEntry& srv = m_serverList[sel];
    m_config.gameServerIp   = srv.ip;
    m_config.gameServerPort = srv.gamePort;
    SetDlgItemText(IDC_EDIT_GAME_IP, srv.ip);
    SetDlgItemInt(IDC_EDIT_GAME_PORT, srv.gamePort, FALSE);

    CString msg;
    msg.Format(_T("已选择目标区服：%s -> %s:%d"),
        static_cast<LPCTSTR>(srv.name),
        static_cast<LPCTSTR>(srv.ip),
        srv.gamePort);
    AppendLog(msg);
}

void CKzBatchLoginDlg::OnBnClickedSaveConfig()
{
    CollectConfigFromUI(m_config);
    ApplyConfigToUI();
    bool ok1 = ConfigManager::SaveAppConfig(m_config);
    bool ok2 = ConfigManager::SaveAccounts(m_accounts);
    if (ok1 && ok2)
    {
        AppendLog(_T("配置与账号列表已保存到程序目录（config.ini / accounts.csv）。"));
        SetDlgItemText(IDC_STATIC_PROGRESS, _T("配置与账号列表已保存。"));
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
    CollectConfigFromUI(m_config);
    ApplyConfigToUI();
    ConfigManager::SaveAppConfig(m_config);
    ConfigManager::SaveAccounts(m_accounts);

    if (m_config.gameServerIp.IsEmpty())
    {
        AfxMessageBox(_T("请填写游戏服务器 IP 地址（或点击“获取区服”自动拉取）。"), MB_ICONWARNING);
        return;
    }

    std::vector<AccountItem> selectedAccounts;
    for (size_t i = 0; i < m_accounts.size(); ++i)
    {
        if (m_accounts[i].enabled)
        {
            m_accounts[i].linkId = 0;
            m_accounts[i].serverAddr.Format(_T("%s:%d"),
                static_cast<LPCTSTR>(m_config.gameServerIp), m_config.gameServerPort);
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

    CString errMsg;
    if (!m_scheduler.StartBatch(selectedAccounts, m_config, errMsg))
    {
        AfxMessageBox(errMsg, MB_ICONERROR);
        OnBnClickedResetStatus();
        return;
    }

    SetRunningStateUI(true);
    CString status;
    status.Format(_T("正在批量登录 %u 个角色 -> %s:%d ..."),
        static_cast<unsigned int>(selectedAccounts.size()),
        static_cast<LPCTSTR>(m_config.gameServerIp),
        m_config.gameServerPort);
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
