#include "stdafx.h"
#include "AccountEditDlg.h"

IMPLEMENT_DYNAMIC(CAccountEditDlg, CDialog)

CAccountEditDlg::CAccountEditDlg(CWnd* pParent)
    : CDialog(CAccountEditDlg::IDD, pParent)
    , m_isEditMode(false)
    , m_bEnabled(TRUE)
{
}

CAccountEditDlg::~CAccountEditDlg()
{
}

void CAccountEditDlg::SetEditMode(bool isEditMode, const AccountItem& item)
{
    m_isEditMode = isEditMode;
    m_item       = item;
}

void CAccountEditDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);
    DDX_Text(pDX, IDC_EDIT_ACC_ACCOUNT, m_strAccount);
    DDX_Text(pDX, IDC_EDIT_ACC_PASSWORD, m_strPassword);
    DDX_Text(pDX, IDC_EDIT_ACC_ROLENAME, m_strRoleName);
    DDX_Text(pDX, IDC_EDIT_ACC_REMARK, m_strRemark);
    DDX_Check(pDX, IDC_CHK_ACC_ENABLED, m_bEnabled);
}

BEGIN_MESSAGE_MAP(CAccountEditDlg, CDialog)
END_MESSAGE_MAP()

BOOL CAccountEditDlg::OnInitDialog()
{
    CDialog::OnInitDialog();

    SetWindowText(m_isEditMode ? _T("编辑账号信息") : _T("添加账号信息"));

    m_strAccount  = m_item.account;
    m_strPassword = m_item.password;
    m_strRoleName = m_item.roleName;
    m_strRemark   = m_item.remark;
    m_bEnabled    = m_item.enabled ? TRUE : FALSE;

    UpdateData(FALSE);

    CWnd* pAccEdit = GetDlgItem(IDC_EDIT_ACC_ACCOUNT);
    if (pAccEdit != NULL)
    {
        pAccEdit->SetFocus();
        return FALSE;
    }

    return TRUE;
}

void CAccountEditDlg::OnOK()
{
    if (!UpdateData(TRUE))
    {
        return;
    }

    m_strAccount.Trim();
    m_strPassword.Trim();
    m_strRoleName.Trim();
    m_strRemark.Trim();

    if (m_strAccount.IsEmpty())
    {
        AfxMessageBox(_T("请输入账号。"), MB_ICONWARNING);
        GetDlgItem(IDC_EDIT_ACC_ACCOUNT)->SetFocus();
        return;
    }

    if (m_strPassword.IsEmpty())
    {
        AfxMessageBox(_T("请输入密码。"), MB_ICONWARNING);
        GetDlgItem(IDC_EDIT_ACC_PASSWORD)->SetFocus();
        return;
    }

    if (m_strRoleName.IsEmpty())
    {
        AfxMessageBox(_T("请输入角色名（客户端模式也可填 1~8 代表角色槽位）。"), MB_ICONWARNING);
        GetDlgItem(IDC_EDIT_ACC_ROLENAME)->SetFocus();
        return;
    }

    m_item.account  = m_strAccount;
    m_item.password = m_strPassword;
    m_item.roleName = m_strRoleName;
    m_item.remark   = m_strRemark;
    m_item.enabled  = (m_bEnabled != FALSE);

    CDialog::OnOK();
}
