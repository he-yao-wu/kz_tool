#pragma once

#include "Resource.h"
#include "ToolAuthClient.h"

class CToolLoginDlg : public CDialog
{
    DECLARE_DYNAMIC(CToolLoginDlg)

public:
    CToolLoginDlg(CWnd* pParent = NULL);
    virtual ~CToolLoginDlg();

    enum { IDD = IDD_TOOL_LOGIN_DIALOG };

    const ToolAuthSession& GetAuthSession() const { return m_session; }

protected:
    virtual void DoDataExchange(CDataExchange* pDX);
    virtual BOOL OnInitDialog();
    virtual void OnOK();

    DECLARE_MESSAGE_MAP()

private:
    HICON           m_hIcon;
    CString         m_strServerUrl;
    CString         m_strAccount;
    CString         m_strPassword;
    BOOL            m_bRemember;

    ToolAuthSession m_session;
};
