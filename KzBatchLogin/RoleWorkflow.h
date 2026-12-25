#pragma once

#include "AccountModel.h"
#include <vector>
#include <map>

// 单条定时流程节点（到点自动切换到该剧本，结束后可自动切回本角色常态功能）
struct WorkflowNode
{
    int     id;
    bool    enabled;
    int     hour;              // 0..23
    int     minute;            // 0..59
    CString title;             // 节点展示名，如：南京BOSS / 自动做火眼任务
    CString scriptParam;       // 客户端 Lua 剧本名（对应 qa_runner.lua）
    int     durationMinutes;   // 预计持续分钟数（>0 且 returnToDefault=true 时到期自动回常态；0=持续到下一节点）
    bool    returnToDefault;   // 持续结束后是否自动切回本角色的常态功能

    WorkflowNode()
        : id(0)
        , enabled(true)
        , hour(10)
        , minute(0)
        , durationMinutes(15)
        , returnToDefault(true)
    {
    }
};

// 单个角色的完整独立流程配置（常态功能 + 定时流程节点列表，统一走客户端 Lua 剧本通道）
struct RoleWorkflow
{
    CString                   roleKey;          // 唯一键：账号|角色名（小写归一化）
    bool                      workflowEnabled;  // 是否启用本角色的流程编排
    CString                   defaultTitle;     // 常态功能名称，如：航母挂机 / 南沙挂机 / 原地待机
    CString                   defaultParam;     // 常态剧本名（留空表示原地待机）
    std::vector<WorkflowNode> nodes;            // 定时流程节点（按时间先后排序）

    RoleWorkflow()
        : workflowEnabled(false)
        , defaultTitle(_T("原地待机"))
    {
    }
};

// 全部角色的流程仓库（持久化到 role_workflows.tsv，支持跨角色一键复制）
class RoleWorkflowStore
{
public:
    static CString MakeRoleKey(const CString& account, const CString& roleName);
    static CString MakeRoleKey(const AccountItem& item);
    static CString GetDefaultFilePath();
    static CString FormatTimeHM(int hour, int minute);
    static CString FormatSummary(const RoleWorkflow& wf);
    static void    SortNodesByTime(std::vector<WorkflowNode>& nodes);

    bool Load(const CString& filePath = _T(""));
    bool Save(const CString& filePath = _T("")) const;

    bool HasWorkflow(const CString& roleKey) const;
    RoleWorkflow GetWorkflow(const CString& roleKey) const;
    void SetWorkflow(const RoleWorkflow& wf);
    void RemoveWorkflow(const CString& roleKey);

    // 将源角色的流程完整复制给目标角色列表
    int CopyWorkflowToTargets(const CString& srcKey, const std::vector<CString>& targetKeys);

private:
    static CString EscapeTabField(const CString& s);
    static CString UnescapeTabField(const CString& s);
    static void    SplitTabLine(const CString& line, std::vector<CString>& outCols);

private:
    std::map<CString, RoleWorkflow> m_workflows;
};
