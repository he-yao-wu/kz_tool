#include "stdafx.h"
#include "RoleWorkflowDlg.h"

IMPLEMENT_DYNAMIC(CRoleWorkflowDlg, CDialog)

namespace
{
    struct FeatureCatalogItem
    {
        LPCTSTR listLabel;
        LPCTSTR shortTitle;
        LPCTSTR scriptParam;
        bool    preferDefault;
        int     defaultHour;
        int     defaultMinute;
        int     defaultDurationMin;
    };

    // 左侧全部可用功能清单（统一走客户端 Lua 剧本，选中后一键加入右侧流程或设为常态）
    const FeatureCatalogItem kFeatureCatalog[] = {
        { _T("1. 航母挂机 (常态)"),          _T("航母挂机"),       _T("hangmu_idle"),       true,  0,  0,  0 },
        { _T("2. 南沙挂机 (常态)"),          _T("南沙挂机"),       _T("nansha_idle"),       true,  0,  0,  0 },
        { _T("3. 南京BOSS"),                 _T("南京BOSS"),       _T("boss_nanjing"),      false, 10, 0,  15 },
        { _T("4. 天津BOSS"),                 _T("天津BOSS"),       _T("boss_tianjin"),      false, 10, 30, 15 },
        { _T("5. 沈阳BOSS"),                 _T("沈阳BOSS"),       _T("boss_shenyang"),     false, 11, 0,  15 },
        { _T("6. 胡康BOSS"),                 _T("胡康BOSS"),       _T("boss_hukang"),       false, 11, 0,  15 },
        { _T("7. 基地打小动物"),             _T("基地打小动物"),   _T("jidi_idle"),         false, 12, 0,  30 },
        { _T("8. 航母找中将"),               _T("航母找中将"),     _T("hangmu_zhongjiang"), false, 14, 0,  15 },
        { _T("9. 自动做火眼任务"),           _T("自动做火眼任务"), _T("huoyan_task"),       false, 13, 0,  20 },
        { _T("10. 北平 -> 南沙自动跳转"),    _T("北平去南沙"),     _T("beiping_to_nansha"), false, 9,  0,  10 },
        { _T("11. 联通测试(输出地图坐标)"),  _T("状态测试"),       _T("info"),              false, 10, 0,  1 }
    };
}

CRoleWorkflowDlg::CRoleWorkflowDlg(CWnd* pParent)
    : CDialog(CRoleWorkflowDlg::IDD, pParent)
    , m_pScheduler(NULL)
    , m_hasOtherChecked(false)
    , m_copyToCheckedRequested(false)
    , m_updatingList(false)
    , m_nextNodeId(1)
{
}

CRoleWorkflowDlg::~CRoleWorkflowDlg()
{
}

void CRoleWorkflowDlg::InitContext(
    const AccountItem& targetAccount,
    const RoleWorkflow& initialWorkflow,
    BatchLoginScheduler* pScheduler,
    bool hasOtherCheckedAccounts)
{
    m_account                = targetAccount;
    m_workflow               = initialWorkflow;
    m_workflow.roleKey       = RoleWorkflowStore::MakeRoleKey(targetAccount);
    m_pScheduler             = pScheduler;
    m_hasOtherChecked        = hasOtherCheckedAccounts;
    m_copyToCheckedRequested = false;

    m_nextNodeId = 1;
    for (size_t i = 0; i < m_workflow.nodes.size(); ++i)
    {
        if (m_workflow.nodes[i].id >= m_nextNodeId)
        {
            m_nextNodeId = m_workflow.nodes[i].id + 1;
        }
    }
}

void CRoleWorkflowDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_LIST_WF_CATALOG, m_listCatalog);
    DDX_Control(pDX, IDC_LIST_WF_NODES, m_listNodes);
}

BEGIN_MESSAGE_MAP(CRoleWorkflowDlg, CDialog)
    ON_LBN_DBLCLK(IDC_LIST_WF_CATALOG, &CRoleWorkflowDlg::OnLbnDblclkCatalog)
    ON_BN_CLICKED(IDC_BTN_WF_ADD_FROM_CATALOG, &CRoleWorkflowDlg::OnBnClickedAddFromCatalog)
    ON_BN_CLICKED(IDC_BTN_WF_SET_AS_DEFAULT, &CRoleWorkflowDlg::OnBnClickedSetAsDefault)
    ON_BN_CLICKED(IDC_RADIO_WF_MODE_DEF, &CRoleWorkflowDlg::OnBnClickedModeRadio)
    ON_BN_CLICKED(IDC_RADIO_WF_MODE_TIMED, &CRoleWorkflowDlg::OnBnClickedModeRadio)
    ON_BN_CLICKED(IDC_BTN_WF_UPDATE_ITEM, &CRoleWorkflowDlg::OnBnClickedUpdateItem)
    ON_BN_CLICKED(IDC_BTN_WF_DEL_NODE, &CRoleWorkflowDlg::OnBnClickedDelNode)
    ON_BN_CLICKED(IDC_BTN_WF_TEST_NODE, &CRoleWorkflowDlg::OnBnClickedTestNode)
    ON_BN_CLICKED(IDC_BTN_WF_STOP_ROLE, &CRoleWorkflowDlg::OnBnClickedStopRole)
    ON_BN_CLICKED(IDC_BTN_WF_COPY_CHECKED, &CRoleWorkflowDlg::OnBnClickedCopyChecked)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_LIST_WF_NODES, &CRoleWorkflowDlg::OnLvnItemchangedNodes)
END_MESSAGE_MAP()

BOOL CRoleWorkflowDlg::OnInitDialog()
{
    CDialog::OnInitDialog();

    CString title;
    title.Format(_T("角色流程设置 - [%s] (账号: %s)"),
        static_cast<LPCTSTR>(m_account.roleName.IsEmpty() ? m_account.account : m_account.roleName),
        static_cast<LPCTSTR>(m_account.account));
    SetWindowText(title);

    CButton* pChkOn = static_cast<CButton*>(GetDlgItem(IDC_CHK_WF_ENABLED));
    if (pChkOn != NULL)
    {
        pChkOn->SetCheck(m_workflow.workflowEnabled ? BST_CHECKED : BST_UNCHECKED);
    }

    InitCatalogList();
    InitFlowListCtrl();
    RefreshFlowList();
    LoadSelectedRowToEditor();
    UpdateEditorEnableStates();

    return TRUE;
}

void CRoleWorkflowDlg::InitCatalogList()
{
    m_listCatalog.ResetContent();
    for (size_t i = 0; i < _countof(kFeatureCatalog); ++i)
    {
        m_listCatalog.AddString(kFeatureCatalog[i].listLabel);
    }
    if (m_listCatalog.GetCount() > 0)
    {
        m_listCatalog.SetCurSel(0);
    }
}

void CRoleWorkflowDlg::InitFlowListCtrl()
{
    m_listNodes.SetExtendedStyle(
        LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_CHECKBOXES | LVS_EX_DOUBLEBUFFER);

    m_listNodes.InsertColumn(0, _T("启用/时机"), LVCFMT_LEFT, 76);
    m_listNodes.InsertColumn(1, _T("功能名称"),  LVCFMT_LEFT, 120);
    m_listNodes.InsertColumn(2, _T("时长"),      LVCFMT_LEFT, 60);
    m_listNodes.InsertColumn(3, _T("剧本名"),    LVCFMT_LEFT, 168);
}

bool CRoleWorkflowDlg::HasDefaultRow() const
{
    return !m_workflow.defaultParam.IsEmpty();
}

int CRoleWorkflowDlg::GetSelectedFlowRow() const
{
    POSITION pos = m_listNodes.GetFirstSelectedItemPosition();
    if (pos == NULL)
    {
        return -1;
    }
    return m_listNodes.GetNextSelectedItem(pos);
}

int CRoleWorkflowDlg::FindNodeIndexById(int nodeId) const
{
    for (size_t i = 0; i < m_workflow.nodes.size(); ++i)
    {
        if (m_workflow.nodes[i].id == nodeId)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int CRoleWorkflowDlg::AllocateNodeId()
{
    return m_nextNodeId++;
}

void CRoleWorkflowDlg::RefreshFlowList(int selectItemData)
{
    RoleWorkflowStore::SortNodesByTime(m_workflow.nodes);

    m_updatingList = true;
    m_listNodes.SetRedraw(FALSE);
    m_listNodes.DeleteAllItems();

    int rowToSelect = -1;

    // 第 0 行固定显示“常态默认”功能（如有）
    if (HasDefaultRow())
    {
        int row = m_listNodes.InsertItem(0, _T("常态默认"));
        m_listNodes.SetItemData(row, 0);
        m_listNodes.SetCheck(row, TRUE);
        m_listNodes.SetItemText(row, 1, m_workflow.defaultTitle.IsEmpty() ? m_workflow.defaultParam : m_workflow.defaultTitle);
        m_listNodes.SetItemText(row, 2, _T("空闲常驻"));
        m_listNodes.SetItemText(row, 3, m_workflow.defaultParam);
        if (selectItemData == 0)
        {
            rowToSelect = row;
        }
    }

    // 后续行显示按时间排序的定时流程节点
    for (size_t i = 0; i < m_workflow.nodes.size(); ++i)
    {
        const WorkflowNode& n = m_workflow.nodes[i];
        int insertPos = m_listNodes.GetItemCount();
        int row = m_listNodes.InsertItem(insertPos, RoleWorkflowStore::FormatTimeHM(n.hour, n.minute));
        m_listNodes.SetItemData(row, static_cast<DWORD_PTR>(n.id));
        m_listNodes.SetCheck(row, n.enabled ? TRUE : FALSE);
        m_listNodes.SetItemText(row, 1, n.title);

        CString durText;
        if (n.durationMinutes > 0)
        {
            durText.Format(_T("%d分"), n.durationMinutes);
        }
        else
        {
            durText = _T("不限时");
        }
        m_listNodes.SetItemText(row, 2, durText);
        m_listNodes.SetItemText(row, 3, n.scriptParam);

        if (selectItemData == n.id)
        {
            rowToSelect = row;
        }
    }

    if (rowToSelect < 0 && m_listNodes.GetItemCount() > 0)
    {
        rowToSelect = 0;
    }

    if (rowToSelect >= 0 && rowToSelect < m_listNodes.GetItemCount())
    {
        m_listNodes.SetItemState(rowToSelect, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_listNodes.EnsureVisible(rowToSelect, FALSE);
    }

    m_listNodes.SetRedraw(TRUE);
    m_listNodes.Invalidate();
    m_updatingList = false;
}

void CRoleWorkflowDlg::LoadSelectedRowToEditor()
{
    int row = GetSelectedFlowRow();
    if (row < 0)
    {
        CheckRadioButton(IDC_RADIO_WF_MODE_DEF, IDC_RADIO_WF_MODE_TIMED, IDC_RADIO_WF_MODE_TIMED);
        SetDlgItemInt(IDC_EDIT_WF_HOUR, 10, FALSE);
        SetDlgItemInt(IDC_EDIT_WF_MIN, 0, FALSE);
        SetDlgItemInt(IDC_EDIT_WF_DURATION, 15, FALSE);
        SetDlgItemText(IDC_EDIT_WF_ITEM_PARAM, _T(""));
        UpdateEditorEnableStates();
        return;
    }

    int itemData = static_cast<int>(m_listNodes.GetItemData(row));
    if (itemData == 0)
    {
        CheckRadioButton(IDC_RADIO_WF_MODE_DEF, IDC_RADIO_WF_MODE_TIMED, IDC_RADIO_WF_MODE_DEF);
        SetDlgItemInt(IDC_EDIT_WF_HOUR, 10, FALSE);
        SetDlgItemInt(IDC_EDIT_WF_MIN, 0, FALSE);
        SetDlgItemInt(IDC_EDIT_WF_DURATION, 0, FALSE);
        CButton* pRet = static_cast<CButton*>(GetDlgItem(IDC_CHK_WF_RETURN_DEF));
        if (pRet != NULL) pRet->SetCheck(BST_UNCHECKED);
        SetDlgItemText(IDC_EDIT_WF_ITEM_PARAM, m_workflow.defaultParam);
    }
    else
    {
        int nodeIdx = FindNodeIndexById(itemData);
        if (nodeIdx >= 0)
        {
            const WorkflowNode& n = m_workflow.nodes[nodeIdx];
            CheckRadioButton(IDC_RADIO_WF_MODE_DEF, IDC_RADIO_WF_MODE_TIMED, IDC_RADIO_WF_MODE_TIMED);
            SetDlgItemInt(IDC_EDIT_WF_HOUR, n.hour, FALSE);
            SetDlgItemInt(IDC_EDIT_WF_MIN, n.minute, FALSE);
            SetDlgItemInt(IDC_EDIT_WF_DURATION, n.durationMinutes, FALSE);
            CButton* pRet = static_cast<CButton*>(GetDlgItem(IDC_CHK_WF_RETURN_DEF));
            if (pRet != NULL) pRet->SetCheck(n.returnToDefault ? BST_CHECKED : BST_UNCHECKED);
            SetDlgItemText(IDC_EDIT_WF_ITEM_PARAM, n.scriptParam);
        }
    }

    UpdateEditorEnableStates();
}

void CRoleWorkflowDlg::UpdateEditorEnableStates()
{
    bool hasSel = (GetSelectedFlowRow() >= 0);
    bool isTimed = (GetCheckedRadioButton(IDC_RADIO_WF_MODE_DEF, IDC_RADIO_WF_MODE_TIMED) == IDC_RADIO_WF_MODE_TIMED);
    bool isOnline = (m_pScheduler != NULL && m_pScheduler->IsAccountOnline(m_account.id));

    const UINT itemCtrls[] = {
        IDC_RADIO_WF_MODE_DEF,
        IDC_RADIO_WF_MODE_TIMED,
        IDC_EDIT_WF_ITEM_PARAM,
        IDC_BTN_WF_UPDATE_ITEM,
        IDC_BTN_WF_DEL_NODE
    };
    for (size_t i = 0; i < _countof(itemCtrls); ++i)
    {
        CWnd* p = GetDlgItem(itemCtrls[i]);
        if (p != NULL) p->EnableWindow(hasSel);
    }

    const UINT timedCtrls[] = {
        IDC_EDIT_WF_HOUR,
        IDC_EDIT_WF_MIN,
        IDC_EDIT_WF_DURATION,
        IDC_CHK_WF_RETURN_DEF
    };
    for (size_t i = 0; i < _countof(timedCtrls); ++i)
    {
        CWnd* p = GetDlgItem(timedCtrls[i]);
        if (p != NULL) p->EnableWindow(hasSel && isTimed);
    }

    CWnd* pTest = GetDlgItem(IDC_BTN_WF_TEST_NODE);
    CWnd* pStop = GetDlgItem(IDC_BTN_WF_STOP_ROLE);
    CWnd* pCopy = GetDlgItem(IDC_BTN_WF_COPY_CHECKED);
    if (pTest != NULL) pTest->EnableWindow(isOnline && hasSel);
    if (pStop != NULL) pStop->EnableWindow(isOnline);
    if (pCopy != NULL) pCopy->EnableWindow(m_hasOtherChecked);
}

void CRoleWorkflowDlg::OnLbnDblclkCatalog()
{
    OnBnClickedAddFromCatalog();
}

void CRoleWorkflowDlg::OnBnClickedAddFromCatalog()
{
    int sel = m_listCatalog.GetCurSel();
    if (sel < 0 || static_cast<size_t>(sel) >= _countof(kFeatureCatalog))
    {
        AfxMessageBox(_T("请先在左侧功能清单中选中一项功能。"), MB_ICONINFORMATION);
        return;
    }

    const FeatureCatalogItem& item = kFeatureCatalog[sel];

    CButton* pChkOn = static_cast<CButton*>(GetDlgItem(IDC_CHK_WF_ENABLED));
    if (pChkOn != NULL) pChkOn->SetCheck(BST_CHECKED);
    m_workflow.workflowEnabled = true;

    if (item.preferDefault && !HasDefaultRow())
    {
        m_workflow.defaultTitle = item.shortTitle;
        m_workflow.defaultParam = item.scriptParam;
        RefreshFlowList(0);
        LoadSelectedRowToEditor();
        return;
    }

    WorkflowNode node;
    node.id              = AllocateNodeId();
    node.enabled         = true;
    node.hour            = item.defaultHour;
    node.minute          = item.defaultMinute;
    node.title           = item.shortTitle;
    node.scriptParam     = item.scriptParam;
    node.durationMinutes = item.defaultDurationMin;
    node.returnToDefault = (item.defaultDurationMin > 0);

    m_workflow.nodes.push_back(node);
    RefreshFlowList(node.id);
    LoadSelectedRowToEditor();
}

void CRoleWorkflowDlg::OnBnClickedSetAsDefault()
{
    int sel = m_listCatalog.GetCurSel();
    if (sel < 0 || static_cast<size_t>(sel) >= _countof(kFeatureCatalog))
    {
        AfxMessageBox(_T("请先在左侧功能清单中选中要设为常态的功能。"), MB_ICONINFORMATION);
        return;
    }

    const FeatureCatalogItem& item = kFeatureCatalog[sel];
    CButton* pChkOn = static_cast<CButton*>(GetDlgItem(IDC_CHK_WF_ENABLED));
    if (pChkOn != NULL) pChkOn->SetCheck(BST_CHECKED);
    m_workflow.workflowEnabled = true;

    m_workflow.defaultTitle = item.shortTitle;
    m_workflow.defaultParam = item.scriptParam;

    RefreshFlowList(0);
    LoadSelectedRowToEditor();
}

void CRoleWorkflowDlg::OnBnClickedModeRadio()
{
    UpdateEditorEnableStates();
}

void CRoleWorkflowDlg::OnBnClickedUpdateItem()
{
    int row = GetSelectedFlowRow();
    if (row < 0)
    {
        return;
    }

    int itemData = static_cast<int>(m_listNodes.GetItemData(row));
    bool wantDefault = (GetCheckedRadioButton(IDC_RADIO_WF_MODE_DEF, IDC_RADIO_WF_MODE_TIMED) == IDC_RADIO_WF_MODE_DEF);

    CString param;
    GetDlgItemText(IDC_EDIT_WF_ITEM_PARAM, param);
    param.Trim();
    if (param.IsEmpty())
    {
        AfxMessageBox(_T("剧本名称不能为空。"), MB_ICONWARNING);
        return;
    }

    if (wantDefault)
    {
        CString keepTitle = m_workflow.defaultTitle;
        if (itemData > 0)
        {
            int idx = FindNodeIndexById(itemData);
            if (idx >= 0)
            {
                keepTitle = m_workflow.nodes[idx].title;
                m_workflow.nodes.erase(m_workflow.nodes.begin() + idx);
            }
        }
        m_workflow.defaultTitle = keepTitle.IsEmpty() ? param : keepTitle;
        m_workflow.defaultParam = param;
        RefreshFlowList(0);
        LoadSelectedRowToEditor();
        return;
    }

    BOOL okH = FALSE, okM = FALSE, okD = FALSE;
    int hour = static_cast<int>(GetDlgItemInt(IDC_EDIT_WF_HOUR, &okH, FALSE));
    int min  = static_cast<int>(GetDlgItemInt(IDC_EDIT_WF_MIN, &okM, FALSE));
    int dur  = static_cast<int>(GetDlgItemInt(IDC_EDIT_WF_DURATION, &okD, FALSE));
    if (!okH || hour < 0 || hour > 23 || !okM || min < 0 || min > 59)
    {
        AfxMessageBox(_T("请输入有效时间（小时 0~23，分钟 0~59）。"), MB_ICONWARNING);
        return;
    }
    if (!okD || dur < 0 || dur > 720)
    {
        dur = 15;
    }
    CButton* pRet = static_cast<CButton*>(GetDlgItem(IDC_CHK_WF_RETURN_DEF));
    bool retDef = (pRet != NULL && pRet->GetCheck() == BST_CHECKED);

    if (itemData == 0)
    {
        WorkflowNode node;
        node.id              = AllocateNodeId();
        node.enabled         = true;
        node.hour            = hour;
        node.minute          = min;
        node.title           = m_workflow.defaultTitle.IsEmpty() ? param : m_workflow.defaultTitle;
        node.scriptParam     = param;
        node.durationMinutes = dur;
        node.returnToDefault = retDef;

        m_workflow.defaultTitle = _T("原地待机");
        m_workflow.defaultParam.Empty();
        m_workflow.nodes.push_back(node);
        RefreshFlowList(node.id);
        LoadSelectedRowToEditor();
    }
    else
    {
        int idx = FindNodeIndexById(itemData);
        if (idx >= 0)
        {
            m_workflow.nodes[idx].hour            = hour;
            m_workflow.nodes[idx].minute          = min;
            m_workflow.nodes[idx].scriptParam     = param;
            m_workflow.nodes[idx].durationMinutes = dur;
            m_workflow.nodes[idx].returnToDefault = retDef;
            RefreshFlowList(itemData);
            LoadSelectedRowToEditor();
        }
    }
}

void CRoleWorkflowDlg::OnBnClickedDelNode()
{
    int row = GetSelectedFlowRow();
    if (row < 0)
    {
        AfxMessageBox(_T("请先在右侧流程表中选中要删除的项。"), MB_ICONINFORMATION);
        return;
    }

    int itemData = static_cast<int>(m_listNodes.GetItemData(row));
    if (itemData == 0)
    {
        m_workflow.defaultTitle = _T("原地待机");
        m_workflow.defaultParam.Empty();
    }
    else
    {
        int idx = FindNodeIndexById(itemData);
        if (idx >= 0)
        {
            m_workflow.nodes.erase(m_workflow.nodes.begin() + idx);
        }
    }

    RefreshFlowList();
    LoadSelectedRowToEditor();
}

void CRoleWorkflowDlg::OnLvnItemchangedNodes(NMHDR* pNMHDR, LRESULT* pResult)
{
    LPNMLISTVIEW pNMLV = reinterpret_cast<LPNMLISTVIEW>(pNMHDR);
    if (!m_updatingList && pNMLV != NULL && (pNMLV->uChanged & LVIF_STATE))
    {
        UINT oldCheck = (pNMLV->uOldState & LVIS_STATEIMAGEMASK);
        UINT newCheck = (pNMLV->uNewState & LVIS_STATEIMAGEMASK);
        if (oldCheck != 0 && newCheck != 0 && oldCheck != newCheck)
        {
            int itemData = static_cast<int>(m_listNodes.GetItemData(pNMLV->iItem));
            if (itemData > 0)
            {
                int idx = FindNodeIndexById(itemData);
                if (idx >= 0)
                {
                    m_workflow.nodes[idx].enabled = (m_listNodes.GetCheck(pNMLV->iItem) != FALSE);
                }
            }
        }

        if ((pNMLV->uNewState & LVIS_SELECTED) && !(pNMLV->uOldState & LVIS_SELECTED))
        {
            LoadSelectedRowToEditor();
        }
    }
    *pResult = 0;
}

void CRoleWorkflowDlg::OnBnClickedTestNode()
{
    if (m_pScheduler == NULL || !m_pScheduler->IsAccountOnline(m_account.id))
    {
        AfxMessageBox(_T("该角色当前未在线，请先在主界面点击“批量启动客户端”进游戏后再试跑。"), MB_ICONINFORMATION);
        return;
    }

    int row = GetSelectedFlowRow();
    if (row < 0)
    {
        AfxMessageBox(_T("请先在右侧流程中选中要试跑的功能项。"), MB_ICONINFORMATION);
        return;
    }

    CString param;
    GetDlgItemText(IDC_EDIT_WF_ITEM_PARAM, param);
    param.Trim();
    if (param.IsEmpty())
    {
        AfxMessageBox(_T("当前选中项的剧本名为空，无法试跑。"), MB_ICONWARNING);
        return;
    }

    int triggered = 0;
    CString errMsg;
    if (!m_pScheduler->TriggerRoleActions(m_account.id, param, triggered, errMsg))
    {
        AfxMessageBox(errMsg, MB_ICONWARNING);
    }
}

void CRoleWorkflowDlg::OnBnClickedStopRole()
{
    if (m_pScheduler != NULL)
    {
        m_pScheduler->StopRoleActions(m_account.id);
    }
}

void CRoleWorkflowDlg::OnBnClickedCopyChecked()
{
    CButton* pChkOn = static_cast<CButton*>(GetDlgItem(IDC_CHK_WF_ENABLED));
    m_workflow.workflowEnabled = (pChkOn != NULL && pChkOn->GetCheck() == BST_CHECKED);

    if (AfxMessageBox(_T("确定将当前角色的完整流程保存并复制套用到所有其他已勾选角色吗？"),
            MB_YESNO | MB_ICONQUESTION) == IDYES)
    {
        m_copyToCheckedRequested = true;
        CDialog::OnOK();
    }
}

void CRoleWorkflowDlg::OnOK()
{
    CButton* pChkOn = static_cast<CButton*>(GetDlgItem(IDC_CHK_WF_ENABLED));
    m_workflow.workflowEnabled = (pChkOn != NULL && pChkOn->GetCheck() == BST_CHECKED);
    RoleWorkflowStore::SortNodesByTime(m_workflow.nodes);
    CDialog::OnOK();
}
