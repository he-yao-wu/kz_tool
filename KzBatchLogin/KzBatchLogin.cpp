#include "stdafx.h"
#include "KzBatchLogin.h"
#include "ToolLoginDlg.h"
#include "KzBatchLoginDlg.h"
#include "KzProtocolClient.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

BEGIN_MESSAGE_MAP(CKzBatchLoginApp, CWinApp)
    ON_COMMAND(ID_HELP, &CWinApp::OnHelp)
END_MESSAGE_MAP()

CKzBatchLoginApp::CKzBatchLoginApp()
{
}

CKzBatchLoginApp theApp;

BOOL CKzBatchLoginApp::InitInstance()
{
    INITCOMMONCONTROLSEX InitCtrls;
    InitCtrls.dwSize = sizeof(InitCtrls);
    InitCtrls.dwICC = ICC_WIN95_CLASSES;
    InitCommonControlsEx(&InitCtrls);

    CWinApp::InitInstance();

    if (!KzProtocolClient::GlobalInit())
    {
        AfxMessageBox(_T("初始化 Winsock2 网络库失败！"), MB_ICONERROR);
        return FALSE;
    }

    SetRegistryKey(_T("KzBatchLoginTool"));

    // 1. 启动前先进行 VPS 数据库账号与到期验证，验证不通过直接退出
    CToolLoginDlg loginDlg;
    INT_PTR loginRet = loginDlg.DoModal();
    if (loginRet == -1)
    {
        AfxMessageBox(_T("加载登录验证窗口资源 (IDD_TOOL_LOGIN_DIALOG) 失败，请在 VS2010 中执行“重新生成解决方案”。"), MB_ICONERROR);
        KzProtocolClient::GlobalCleanup();
        return FALSE;
    }
    if (loginRet != IDOK || !loginDlg.GetAuthSession().authenticated)
    {
        KzProtocolClient::GlobalCleanup();
        return FALSE;
    }

    // 2. 验证通过后进入主界面，并传入授权会话用于展示有效期及定时心跳校验
    CKzBatchLoginDlg dlg;
    dlg.SetAuthSession(loginDlg.GetAuthSession());
    m_pMainWnd = &dlg;
    dlg.DoModal();

    KzProtocolClient::GlobalCleanup();
    return FALSE;
}
