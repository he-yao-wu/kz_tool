#pragma once

#include "Resource.h"
#include "AccountModel.h"
#include "RoleWorkflow.h"
#include "BatchLoginScheduler.h"
#include "KzProtocolClient.h"
#include "ToolAuthClient.h"
#include <vector>

class CKzBatchLoginDlg : public CDialog
{
public:
    CKzBatchLoginDlg(CWnd* pParent = NULL);
    virtual ~CKzBatchLoginDlg();

    enum { IDD = IDD_KZBATCHLOGIN_DIALOG };

    void SetAuthSession(const ToolAuthSession& session) { m_authSession = session; }

protected:
    virtual void DoDataExchange(CDataExchange* pDX);
    virtual BOOL OnInitDialog();
    virtual void OnOK();
    virtual void OnCancel();

    afx_msg void OnPaint();
    afx_msg HCURSOR OnQueryDragIcon();
    afx_msg void OnTimer(UINT_PTR nIDEvent);
    afx_msg void OnClose();
    afx_msg void OnDestroy();

    // 服务器与配置
    afx_msg void OnCbnSelchangeComboRunMode();
    afx_msg void OnBnClickedBrowseClient();
    afx_msg void OnCbnSelchangeComboServers();
    afx_msg void OnBnClickedSaveConfig();
    afx_msg void OnBnClickedShowPwd();

    // 账号列表管理与角色流程编排
    afx_msg void OnBnClickedAdd();
    afx_msg void OnBnClickedEdit();
    afx_msg void OnBnClickedRoleWorkflow();
    afx_msg void OnBnClickedDelete();
    afx_msg void OnBnClickedMoveUp();
    afx_msg void OnBnClickedMoveDown();
    afx_msg void OnBnClickedSelectAll();
    afx_msg void OnBnClickedInvertSelect();
    afx_msg void OnBnClickedImport();
    afx_msg void OnBnClickedExport();
    afx_msg void OnNMDblclkListAccounts(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnLvnItemchangedListAccounts(NMHDR* pNMHDR, LRESULT* pResult);

    // 批量执行控制
    afx_msg void OnBnClickedStartLogin();
    afx_msg void OnBnClickedStopLogin();
    afx_msg void OnBnClickedLogoutOne();
    afx_msg void OnBnClickedResetStatus();
    afx_msg void OnBnClickedClearLog();

    // 调度器与后台异步消息处理
    afx_msg LRESULT OnAppItemStatus(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnAppLogMessage(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnAppStatsUpdate(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnAppBatchFinished(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnAppAuthHeartbeatResult(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnAppServersLoaded(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnKickSameAccount(WPARAM wParam, LPARAM lParam);

    DECLARE_MESSAGE_MAP()

private:
    static unsigned __stdcall AuthHeartbeatThreadProc(void* pParam);
    static unsigned __stdcall QueryServersThreadProc(void* pParam);
    static DWORD ComputeAccountHash(const CString& username);
    void ForceExitForAuthFailure(const CString& reason);
    void StartAuthHeartbeatAsync();
    void StartQueryServersAsync();
    void UpdateTitleWithAuthInfo();

    void InitAccountListCtrl();
    void ApplyConfigToUI();
    void UpdateRunModeUI();
    bool CollectConfigFromUI(AppConfig& outConfig);

    void RefreshAccountList(int selectIndex = -1);
    void UpdateAccountRow(int rowIndex);
    int  FindAccountIndexById(int accountId) const;
    int  GetSelectedListIndex() const;
    void SetRunningStateUI(bool isRunning);

    void AppendLog(const CString& text);
    void DrainPendingAppMessages();
    int  AllocateAccountId();

private:
    HICON                       m_hIcon;
    CListCtrl                   m_listAccounts;
    CComboBox                   m_comboRunMode;
    CComboBox                   m_comboServers;
    CEdit                       m_editLog;

    AppConfig                   m_config;
    std::vector<AccountItem>    m_accounts;
    RoleWorkflowStore           m_workflowStore;
    std::vector<KzServerEntry>  m_serverList;
    BatchLoginScheduler         m_scheduler;

    int                         m_nextAccountId;
    bool                        m_updatingList;

    // 授权验证会话与后台心跳状态
    ToolAuthSession             m_authSession;
    HANDLE                      m_hHeartbeatThread;
    bool                        m_heartbeatInFlight;
    int                         m_heartbeatNetFailCount;

    // 自动拉取区服列表后台状态
    HANDLE                      m_hServerQueryThread;
    bool                        m_serverQueryInFlight;
};
