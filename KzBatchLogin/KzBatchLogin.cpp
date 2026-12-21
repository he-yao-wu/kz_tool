#include "stdafx.h"
#include "KzBatchLogin.h"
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

    CKzBatchLoginDlg dlg;
    m_pMainWnd = &dlg;
    dlg.DoModal();

    KzProtocolClient::GlobalCleanup();
    return FALSE;
}
