#pragma once

#include <afxstr.h>
#include <vector>

// ============================================================================
// 1. 通用有限状态机（FSM）抽象骨架
//    可用于任意研发/压测流程的状态迁移与定时 Tick 驱动
// ============================================================================
class IFsmState
{
public:
    virtual ~IFsmState() {}
    virtual int     GetStateId() const = 0;
    virtual LPCTSTR GetStateName() const = 0;
    virtual void    OnEnter() {}
    virtual int     OnTick(DWORD deltaMs) = 0; // 返回下一状态 ID（返回自身 ID 表示保持）
    virtual void    OnExit() {}
};

class SimpleFsm
{
public:
    SimpleFsm();
    ~SimpleFsm();

    void RegisterState(IFsmState* pState); // 外部管理或由 Clear() 释放
    bool TransitionTo(int stateId);
    void Tick(DWORD deltaMs);
    int  GetCurrentStateId() const;
    LPCTSTR GetCurrentStateName() const;

private:
    IFsmState* FindState(int stateId) const;

private:
    std::vector<IFsmState*> m_states;
    IFsmState*              m_pCurrent;
};

// ============================================================================
// 2. 通用每日定时任务调度器（按 HH:MM 触发，防同日重复触发，支持本地 CSV 持久化）
// ============================================================================
struct ScheduledTaskItem
{
    int     id;
    bool    enabled;
    int     hour;         // 0 ~ 23
    int     minute;       // 0 ~ 59
    CString taskName;     // 任务说明（如 "整点接口探活" / "定时状态采样"）
    UINT    cmdId;        // 测试命令 CmdID（如 42=Cmd_Login, 39=Cmd_Game）
    CString commandText;  // 测试命令文本（如 QueryIDServer()）
    CString lastRunDate;  // YYYY-MM-DD（用于保证每天同一时间点只触发一次）
    CString lastResult;   // 最近一次触发结果摘要

    ScheduledTaskItem()
        : id(0)
        , enabled(true)
        , hour(10)
        , minute(0)
        , cmdId(42)
    {
    }
};

class TaskScheduler
{
public:
    TaskScheduler();

    static CString GetDefaultSchedulePath();

    bool LoadFromFile(const CString& filePath = _T(""));
    bool SaveToFile(const CString& filePath = _T("")) const;

    int  AddTask(int hour, int minute, const CString& taskName, UINT cmdId, const CString& commandText, bool enabled = true);
    bool RemoveTaskById(int taskId);
    bool SetTaskEnabled(int taskId, bool enabled);
    void UpdateTaskResult(int taskId, const CString& runDate, const CString& resultText);

    const std::vector<ScheduledTaskItem>& GetTasks() const { return m_tasks; }

    // 检查当前本地时间是否有到达触发点的任务，并将待执行任务输出到 outDueTasks
    void PollDueTasks(const SYSTEMTIME& now, std::vector<ScheduledTaskItem>& outDueTasks);

    static CString FormatDate(const SYSTEMTIME& st);
    static CString FormatTimeHM(int hour, int minute);

private:
    std::vector<ScheduledTaskItem> m_tasks;
    int                            m_nextId;
};
