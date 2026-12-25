#include "stdafx.h"
#include "TaskScheduler.h"
#include "ConfigManager.h"

// ============================================================================
// SimpleFsm 实现
// ============================================================================

SimpleFsm::SimpleFsm()
    : m_pCurrent(NULL)
{
}

SimpleFsm::~SimpleFsm()
{
    m_pCurrent = NULL;
    m_states.clear();
}

void SimpleFsm::RegisterState(IFsmState* pState)
{
    if (pState == NULL)
    {
        return;
    }
    if (FindState(pState->GetStateId()) == NULL)
    {
        m_states.push_back(pState);
    }
}

IFsmState* SimpleFsm::FindState(int stateId) const
{
    for (size_t i = 0; i < m_states.size(); ++i)
    {
        if (m_states[i]->GetStateId() == stateId)
        {
            return m_states[i];
        }
    }
    return NULL;
}

bool SimpleFsm::TransitionTo(int stateId)
{
    IFsmState* pNext = FindState(stateId);
    if (pNext == NULL)
    {
        return false;
    }
    if (m_pCurrent == pNext)
    {
        return true;
    }
    if (m_pCurrent != NULL)
    {
        m_pCurrent->OnExit();
    }
    m_pCurrent = pNext;
    m_pCurrent->OnEnter();
    return true;
}

void SimpleFsm::Tick(DWORD deltaMs)
{
    if (m_pCurrent == NULL)
    {
        return;
    }
    int nextId = m_pCurrent->OnTick(deltaMs);
    if (nextId != m_pCurrent->GetStateId())
    {
        TransitionTo(nextId);
    }
}

int SimpleFsm::GetCurrentStateId() const
{
    return (m_pCurrent != NULL) ? m_pCurrent->GetStateId() : -1;
}

LPCTSTR SimpleFsm::GetCurrentStateName() const
{
    return (m_pCurrent != NULL) ? m_pCurrent->GetStateName() : _T("未初始化");
}

// ============================================================================
// TaskScheduler 实现
// ============================================================================

TaskScheduler::TaskScheduler()
    : m_nextId(1)
{
}

CString TaskScheduler::GetDefaultSchedulePath()
{
    return ConfigManager::GetAppDirectory() + _T("\\schedules.tsv");
}

CString TaskScheduler::FormatDate(const SYSTEMTIME& st)
{
    CString s;
    s.Format(_T("%04d-%02d-%02d"), st.wYear, st.wMonth, st.wDay);
    return s;
}

CString TaskScheduler::FormatTimeHM(int hour, int minute)
{
    CString s;
    s.Format(_T("%02d:%02d"), hour, minute);
    return s;
}

int TaskScheduler::AddTask(int hour, int minute, const CString& taskName, UINT cmdId, const CString& commandText, bool enabled)
{
    if (hour < 0) hour = 0;
    if (hour > 23) hour = 23;
    if (minute < 0) minute = 0;
    if (minute > 59) minute = 59;

    ScheduledTaskItem item;
    item.id          = m_nextId++;
    item.enabled     = enabled;
    item.hour        = hour;
    item.minute      = minute;
    item.taskName    = taskName;
    item.cmdId       = cmdId;
    item.commandText = commandText;
    item.lastResult  = _T("待触发");
    m_tasks.push_back(item);
    return item.id;
}

bool TaskScheduler::RemoveTaskById(int taskId)
{
    for (size_t i = 0; i < m_tasks.size(); ++i)
    {
        if (m_tasks[i].id == taskId)
        {
            m_tasks.erase(m_tasks.begin() + i);
            return true;
        }
    }
    return false;
}

bool TaskScheduler::SetTaskEnabled(int taskId, bool enabled)
{
    for (size_t i = 0; i < m_tasks.size(); ++i)
    {
        if (m_tasks[i].id == taskId)
        {
            m_tasks[i].enabled = enabled;
            return true;
        }
    }
    return false;
}

void TaskScheduler::UpdateTaskResult(int taskId, const CString& runDate, const CString& resultText)
{
    for (size_t i = 0; i < m_tasks.size(); ++i)
    {
        if (m_tasks[i].id == taskId)
        {
            if (!runDate.IsEmpty())
            {
                m_tasks[i].lastRunDate = runDate;
            }
            m_tasks[i].lastResult = resultText;
            return;
        }
    }
}

void TaskScheduler::PollDueTasks(const SYSTEMTIME& now, std::vector<ScheduledTaskItem>& outDueTasks)
{
    outDueTasks.clear();
    CString today = FormatDate(now);

    for (size_t i = 0; i < m_tasks.size(); ++i)
    {
        ScheduledTaskItem& t = m_tasks[i];
        if (!t.enabled)
        {
            continue;
        }
        if (t.hour == static_cast<int>(now.wHour) &&
            t.minute == static_cast<int>(now.wMinute) &&
            t.lastRunDate != today)
        {
            t.lastRunDate = today;
            outDueTasks.push_back(t);
        }
    }
}

bool TaskScheduler::LoadFromFile(const CString& filePath)
{
    m_tasks.clear();
    m_nextId = 1;

    CString path = filePath.IsEmpty() ? GetDefaultSchedulePath() : filePath;
    HANDLE hFile = ::CreateFile(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    DWORD fileSize = ::GetFileSize(hFile, NULL);
    if (fileSize == INVALID_FILE_SIZE || fileSize == 0)
    {
        ::CloseHandle(hFile);
        return true;
    }

    std::vector<BYTE> buf(fileSize + 2, 0);
    DWORD bytesRead = 0;
    BOOL ok = ::ReadFile(hFile, &buf[0], fileSize, &bytesRead, NULL);
    ::CloseHandle(hFile);
    if (!ok || bytesRead == 0)
    {
        return false;
    }

    int offset = (bytesRead >= 3 && buf[0] == 0xEF && buf[1] == 0xBB && buf[2] == 0xBF) ? 3 : 0;
    int needed = ::MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char*>(&buf[offset]), static_cast<int>(bytesRead) - offset, NULL, 0);
    if (needed <= 0)
    {
        return false;
    }

    CString content;
    LPTSTR pDest = content.GetBuffer(needed + 1);
    ::MultiByteToWideChar(CP_UTF8, 0, reinterpret_cast<const char*>(&buf[offset]), static_cast<int>(bytesRead) - offset, pDest, needed);
    pDest[needed] = _T('\0');
    content.ReleaseBuffer(needed);

    int pos = 0;
    int len = content.GetLength();
    while (pos < len)
    {
        int nl = content.Find(_T('\n'), pos);
        if (nl == -1) nl = len;
        CString line = content.Mid(pos, nl - pos);
        pos = nl + 1;
        line.Trim(_T("\r\n"));
        if (line.IsEmpty() || line[0] == _T('#'))
        {
            continue;
        }

        // 格式: enabled \t hour \t minute \t cmdId \t taskName \t commandText
        std::vector<CString> cols;
        int cStart = 0;
        for (int k = 0; k < 5; ++k)
        {
            int tab = line.Find(_T('\t'), cStart);
            if (tab == -1) break;
            cols.push_back(line.Mid(cStart, tab - cStart));
            cStart = tab + 1;
        }
        cols.push_back(line.Mid(cStart));

        if (cols.size() >= 6)
        {
            bool enabled = (_ttoi(cols[0]) != 0);
            int  hour    = _ttoi(cols[1]);
            int  minute  = _ttoi(cols[2]);
            UINT cmdId   = static_cast<UINT>(_ttoi(cols[3]));
            AddTask(hour, minute, cols[4], cmdId, cols[5], enabled);
        }
    }

    return true;
}

bool TaskScheduler::SaveToFile(const CString& filePath) const
{
    CString path = filePath.IsEmpty() ? GetDefaultSchedulePath() : filePath;
    CString text = _T("# enabled\thour\tminute\tcmdId\ttaskName\tcommandText\r\n");

    for (size_t i = 0; i < m_tasks.size(); ++i)
    {
        const ScheduledTaskItem& t = m_tasks[i];
        CString safeName = t.taskName;
        CString safeCmd  = t.commandText;
        safeName.Replace(_T('\t'), _T(' '));
        safeName.Replace(_T('\r'), _T(' '));
        safeName.Replace(_T('\n'), _T(' '));
        safeCmd.Replace(_T('\t'), _T(' '));
        safeCmd.Replace(_T('\r'), _T(' '));
        safeCmd.Replace(_T('\n'), _T(' '));

        CString line;
        line.Format(_T("%d\t%d\t%d\t%u\t%s\t%s\r\n"),
            t.enabled ? 1 : 0,
            t.hour,
            t.minute,
            t.cmdId,
            static_cast<LPCTSTR>(safeName),
            static_cast<LPCTSTR>(safeCmd));
        text += line;
    }

    HANDLE hFile = ::CreateFile(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    const BYTE bom[3] = { 0xEF, 0xBB, 0xBF };
    DWORD written = 0;
    ::WriteFile(hFile, bom, sizeof(bom), &written, NULL);

    int utf8Len = ::WideCharToMultiByte(CP_UTF8, 0, text, text.GetLength(), NULL, 0, NULL, NULL);
    if (utf8Len > 0)
    {
        std::vector<char> utf8Buf(utf8Len);
        ::WideCharToMultiByte(CP_UTF8, 0, text, text.GetLength(), &utf8Buf[0], utf8Len, NULL, NULL);
        ::WriteFile(hFile, &utf8Buf[0], static_cast<DWORD>(utf8Len), &written, NULL);
    }

    ::CloseHandle(hFile);
    return true;
}
