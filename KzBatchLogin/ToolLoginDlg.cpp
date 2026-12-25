#include "stdafx.h"
#include "ToolLoginDlg.h"
#include "ConfigManager.h"

IMPLEMENT_DYNAMIC(CToolLoginDlg, CDialog)

CToolLoginDlg::CToolLoginDlg(CWnd* pParent)
    : CDialog(CToolLoginDlg::IDD, pParent)
    , m_strServerUrl(DEFAULT_AUTH_SERVER_URL)
    , m_bRemember(TRUE)
{
    m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
}

CToolLoginDlg::~CToolLoginDlg()
{
}

void CToolLoginDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);
    DDX_Text(pDX, IDC_EDIT_TOOL_ACCOUNT, m_strAccount);
    DDX_Text(pDX, IDC_EDIT_TOOL_PASSWORD, m_strPassword);
    DDX_Check(pDX, IDC_CHK_REMEMBER_ACC, m_bRemember);
}

BEGIN_MESSAGE_MAP(CToolLoginDlg, CDialog)
END_MESSAGE_MAP()

BOOL CToolLoginDlg::OnInitDialog()
{
    CDialog::OnInitDialog();

    SetIcon(m_hIcon, TRUE);
    SetIcon(m_hIcon, FALSE);

    CString ignoredUrl;
    bool remember = true;
    ConfigManager::LoadAuthSettings(ignoredUrl, m_strAccount, remember);
    // 固定使用内置 VPS 验证地址，不展示也不允许外部配置篡改
    m_strServerUrl = DEFAULT_AUTH_SERVER_URL;
    m_bRemember = remember ? TRUE : FALSE;

    UpdateData(FALSE);

    if (!m_strAccount.IsEmpty())
    {
        CWnd* pPwd = GetDlgItem(IDC_EDIT_TOOL_PASSWORD);
        if (pPwd != NULL)
        {
            pPwd->SetFocus();
            return FALSE;
        }
    }
    else
    {
        CWnd* pAcc = GetDlgItem(IDC_EDIT_TOOL_ACCOUNT);
        if (pAcc != NULL)
        {
            pAcc->SetFocus();
            return FALSE;
        }
    }

    return TRUE;
}

void CToolLoginDlg::OnOK()
{
    if (!UpdateData(TRUE))
    {
        return;
    }

    m_strAccount.Trim();

    if (m_strAccount.IsEmpty())
    {
        SetDlgItemText(IDC_STATIC_AUTH_STATUS, _T("请输入登录账号。"));
        GetDlgItem(IDC_EDIT_TOOL_ACCOUNT)->SetFocus();
        return;
    }

    if (m_strPassword.IsEmpty())
    {
        SetDlgItemText(IDC_STATIC_AUTH_STATUS, _T("请输入登录密码。"));
        GetDlgItem(IDC_EDIT_TOOL_PASSWORD)->SetFocus();
        return;
    }

    SetDlgItemText(IDC_STATIC_AUTH_STATUS, _T("正在校验账号与有效期，请稍候..."));
    CWnd* pOkBtn = GetDlgItem(IDOK);
    if (pOkBtn != NULL)
    {
        pOkBtn->EnableWindow(FALSE);
    }

    CWaitCursor wait;
    ToolAuthSession session;
    CString errMsg;
    bool ok = ToolAuthClient::Login(m_strServerUrl, m_strAccount, m_strPassword, session, errMsg);

    if (pOkBtn != NULL)
    {
        pOkBtn->EnableWindow(TRUE);
    }

    if (!ok)
    {
        SetDlgItemText(IDC_STATIC_AUTH_STATUS, errMsg);
        AfxMessageBox(_T("登录验证失败：\n") + errMsg, MB_ICONWARNING);
        return;
    }

    m_session = session;
    ConfigManager::SaveAuthSettings(_T(""), m_bRemember ? m_strAccount : _T(""), m_bRemember != FALSE);

    CDialog::OnOK();
}
