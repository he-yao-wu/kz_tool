#pragma once

#include "Resource.h"
#include "AccountModel.h"

class CAccountEditDlg : public CDialog
{
    DECLARE_DYNAMIC(CAccountEditDlg)

public:
    CAccountEditDlg(CWnd* pParent = NULL);
    virtual ~CAccountEditDlg();

    enum { IDD = IDD_ACCOUNT_EDIT_DIALOG };

    void SetEditMode(bool isEditMode, const AccountItem& item);
    AccountItem GetResult() const { return m_item; }

protected:
    virtual void DoDataExchange(CDataExchange* pDX);
    virtual BOOL OnInitDialog();
    virtual void OnOK();

    DECLARE_MESSAGE_MAP()

private:
    bool        m_isEditMode;
    AccountItem m_item;

    CString     m_strAccount;
    CString     m_strPassword;
    CString     m_strRoleName;
    CString     m_strRemark;
    BOOL        m_bEnabled;
};
