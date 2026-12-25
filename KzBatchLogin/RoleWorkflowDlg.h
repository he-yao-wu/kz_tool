#pragma once

#include "Resource.h"
#include "RoleWorkflow.h"
#include "BatchLoginScheduler.h"

class CRoleWorkflowDlg : public CDialog
{
    DECLARE_DYNAMIC(CRoleWorkflowDlg)

public:
    CRoleWorkflowDlg(CWnd* pParent = NULL);
    virtual ~CRoleWorkflowDlg();

    enum { IDD = IDD_ROLE_WORKFLOW_DIALOG };

    void InitContext(
        const AccountItem& targetAccount,
        const RoleWorkflow& initialWorkflow,
        BatchLoginScheduler* pScheduler,
        bool hasOtherCheckedAccounts);

    RoleWorkflow GetResultWorkflow() const { return m_workflow; }
    bool         ShouldCopyToChecked() const { return m_copyToCheckedRequested; }

protected:
    virtual void DoDataExchange(CDataExchange* pDX);
    virtual BOOL OnInitDialog();
    virtual void OnOK();

    afx_msg void OnLbnDblclkCatalog();
    afx_msg void OnBnClickedAddFromCatalog();
    afx_msg void OnBnClickedSetAsDefault();
    afx_msg void OnBnClickedModeRadio();
    afx_msg void OnBnClickedUpdateItem();
    afx_msg void OnBnClickedDelNode();
    afx_msg void OnBnClickedTestNode();
    afx_msg void OnBnClickedStopRole();
    afx_msg void OnBnClickedCopyChecked();
    afx_msg void OnLvnItemchangedNodes(NMHDR* pNMHDR, LRESULT* pResult);

    DECLARE_MESSAGE_MAP()

private:
    void InitCatalogList();
    void InitFlowListCtrl();
    void RefreshFlowList(int selectItemData = -1);
    void LoadSelectedRowToEditor();
    void UpdateEditorEnableStates();
    bool HasDefaultRow() const;
    int  GetSelectedFlowRow() const;
    int  FindNodeIndexById(int nodeId) const;
    int  AllocateNodeId();

private:
    AccountItem          m_account;
    RoleWorkflow         m_workflow;
    BatchLoginScheduler* m_pScheduler;
    bool                 m_hasOtherChecked;
    bool                 m_copyToCheckedRequested;
    bool                 m_updatingList;
    int                  m_nextNodeId;

    CListBox             m_listCatalog;
    CListCtrl            m_listNodes;
};
