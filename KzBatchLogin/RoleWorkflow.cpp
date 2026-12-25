#include "stdafx.h"
#include "RoleWorkflow.h"
#include "ConfigManager.h"
#include <algorithm>

namespace
{
    bool CompareWorkflowNodeTime(const WorkflowNode& a, const WorkflowNode& b)
    {
        int ta = a.hour * 60 + a.minute;
        int tb = b.hour * 60 + b.minute;
        if (ta != tb)
        {
            return ta < tb;
        }
        return a.id < b.id;
    }

    bool ReadUtf8TextFile(const CString& filePath, CString& outText)
    {
        outText.Empty();
        HANDLE hFile = ::CreateFile(filePath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hFile == INVALID_HANDLE_VALUE)
        {
            return false;
        }
        DWORD fileSize = ::GetFileSize(hFile, NULL);
        if (fileSize == INVALID_FILE_SIZE || fileSize == 0)
        {
            ::CloseHandle(hFile);
            return (fileSize == 0);
        }

        std::vector<BYTE> buf(fileSize + 2, 0);
        DWORD readBytes = 0;
        BOOL ok = ::ReadFile(hFile, &buf[0], fileSize, &readBytes, NULL);
        ::CloseHandle(hFile);
        if (!ok || readBytes == 0)
        {
            return false;
        }

        int offset = 0;
        if (readBytes >= 3 && buf[0] == 0xEF && buf[1] == 0xBB && buf[2] == 0xBF)
        {
            offset = 3;
        }

        const char* pAnsi = reinterpret_cast<const char*>(&buf[offset]);
        int byteCount = static_cast<int>(readBytes) - offset;
        int needed = ::MultiByteToWideChar(CP_UTF8, 0, pAnsi, byteCount, NULL, 0);
        if (needed > 0)
        {
            LPTSTR pDest = outText.GetBuffer(needed + 1);
            ::MultiByteToWideChar(CP_UTF8, 0, pAnsi, byteCount, pDest, needed);
            pDest[needed] = _T('\0');
            outText.ReleaseBuffer(needed);
        }
        return true;
    }

    bool WriteUtf8TextFile(const CString& filePath, const CString& text)
    {
        HANDLE hFile = ::CreateFile(filePath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hFile == INVALID_HANDLE_VALUE)
        {
            return false;
        }
        const BYTE bom[3] = { 0xEF, 0xBB, 0xBF };
        DWORD written = 0;
        ::WriteFile(hFile, bom, sizeof(bom), &written, NULL);

        if (!text.IsEmpty())
        {
            int utf8Len = ::WideCharToMultiByte(CP_UTF8, 0, text, text.GetLength(), NULL, 0, NULL, NULL);
            if (utf8Len > 0)
            {
                std::vector<char> utf8Buf(utf8Len);
                ::WideCharToMultiByte(CP_UTF8, 0, text, text.GetLength(), &utf8Buf[0], utf8Len, NULL, NULL);
                ::WriteFile(hFile, &utf8Buf[0], static_cast<DWORD>(utf8Len), &written, NULL);
            }
        }
        ::CloseHandle(hFile);
        return true;
    }
}

CString RoleWorkflowStore::MakeRoleKey(const CString& account, const CString& roleName)
{
    CString a = account;
    CString r = roleName;
    a.Trim();
    r.Trim();
    a.MakeLower();
    r.MakeLower();
    return a + _T("|") + r;
}

CString RoleWorkflowStore::MakeRoleKey(const AccountItem& item)
{
    return MakeRoleKey(item.account, item.roleName);
}

CString RoleWorkflowStore::GetDefaultFilePath()
{
    return ConfigManager::GetAppDirectory() + _T("\\role_workflows.tsv");
}

CString RoleWorkflowStore::FormatTimeHM(int hour, int minute)
{
    CString s;
    s.Format(_T("%02d:%02d"), hour, minute);
    return s;
}

void RoleWorkflowStore::SortNodesByTime(std::vector<WorkflowNode>& nodes)
{
    std::sort(nodes.begin(), nodes.end(), CompareWorkflowNodeTime);
}

CString RoleWorkflowStore::FormatSummary(const RoleWorkflow& wf)
{
    if (!wf.workflowEnabled)
    {
        return _T("-");
    }

    int enabledNodes = 0;
    for (size_t i = 0; i < wf.nodes.size(); ++i)
    {
        if (wf.nodes[i].enabled)
        {
            ++enabledNodes;
        }
    }

    CString defName = wf.defaultParam.IsEmpty()
        ? _T("待机")
        : (wf.defaultTitle.IsEmpty() ? wf.defaultParam : wf.defaultTitle);

    CString summary;
    if (enabledNodes > 0 && !wf.defaultParam.IsEmpty())
    {
        summary.Format(_T("常态:%s | 定时%d项"),
            static_cast<LPCTSTR>(defName),
            enabledNodes);
    }
    else if (enabledNodes > 0)
    {
        summary.Format(_T("定时%d项"), enabledNodes);
    }
    else if (!wf.defaultParam.IsEmpty())
    {
        summary.Format(_T("常态:%s"), static_cast<LPCTSTR>(defName));
    }
    else
    {
        summary = _T("-");
    }
    return summary;
}

CString RoleWorkflowStore::EscapeTabField(const CString& s)
{
    CString out = s;
    out.Replace(_T("\r"), _T(" "));
    out.Replace(_T("\n"), _T(" "));
    out.Replace(_T("\t"), _T(" "));
    return out;
}

CString RoleWorkflowStore::UnescapeTabField(const CString& s)
{
    CString out = s;
    out.Trim();
    return out;
}

void RoleWorkflowStore::SplitTabLine(const CString& line, std::vector<CString>& outCols)
{
    outCols.clear();
    int start = 0;
    int len = line.GetLength();
    while (start <= len)
    {
        int tab = line.Find(_T('\t'), start);
        if (tab == -1)
        {
            outCols.push_back(line.Mid(start));
            break;
        }
        outCols.push_back(line.Mid(start, tab - start));
        start = tab + 1;
    }
}

bool RoleWorkflowStore::Load(const CString& filePath)
{
    m_workflows.clear();
    CString path = filePath.IsEmpty() ? GetDefaultFilePath() : filePath;

    CString content;
    if (!ReadUtf8TextFile(path, content))
    {
        return false;
    }

    int start = 0;
    int totalLen = content.GetLength();
    while (start < totalLen)
    {
        int end = content.Find(_T('\n'), start);
        if (end == -1)
        {
            end = totalLen;
        }
        CString line = content.Mid(start, end - start);
        start = end + 1;

        line.Trim(_T("\r\n"));
        if (line.IsEmpty() || line[0] == _T('#'))
        {
            continue;
        }

        std::vector<CString> cols;
        SplitTabLine(line, cols);
        if (cols.empty())
        {
            continue;
        }

        if (cols[0] == _T("WF") && cols.size() >= 6)
        {
            RoleWorkflow wf;
            wf.roleKey         = UnescapeTabField(cols[1]);
            wf.workflowEnabled = (_ttoi(cols[2]) != 0);
            wf.defaultTitle    = UnescapeTabField(cols[4]);
            wf.defaultParam    = UnescapeTabField(cols[5]);
            if (!wf.roleKey.IsEmpty())
            {
                m_workflows[wf.roleKey] = wf;
            }
        }
        else if (cols[0] == _T("NODE") && cols.size() >= 9)
        {
            CString key = UnescapeTabField(cols[1]);
            std::map<CString, RoleWorkflow>::iterator it = m_workflows.find(key);
            if (it != m_workflows.end())
            {
                WorkflowNode node;
                node.id              = static_cast<int>(it->second.nodes.size()) + 1;
                node.enabled         = (_ttoi(cols[2]) != 0);
                node.hour            = _ttoi(cols[3]);
                node.minute          = _ttoi(cols[4]);
                node.title           = UnescapeTabField(cols[5]);
                node.scriptParam     = UnescapeTabField(cols[6]);
                node.durationMinutes = _ttoi(cols[7]);
                node.returnToDefault = (_ttoi(cols[8]) != 0);

                if (node.hour < 0 || node.hour > 23) node.hour = 0;
                if (node.minute < 0 || node.minute > 59) node.minute = 0;
                if (node.durationMinutes < 0) node.durationMinutes = 0;

                if (!node.scriptParam.IsEmpty())
                {
                    it->second.nodes.push_back(node);
                }
            }
        }
    }

    for (std::map<CString, RoleWorkflow>::iterator it = m_workflows.begin(); it != m_workflows.end(); ++it)
    {
        SortNodesByTime(it->second.nodes);
    }

    return true;
}

bool RoleWorkflowStore::Save(const CString& filePath) const
{
    CString path = filePath.IsEmpty() ? GetDefaultFilePath() : filePath;
    CString out = _T("# KzBatchLogin Role Workflows (TSV UTF-8)\r\n");

    for (std::map<CString, RoleWorkflow>::const_iterator it = m_workflows.begin(); it != m_workflows.end(); ++it)
    {
        const RoleWorkflow& wf = it->second;
        CString line;
        line.Format(_T("WF\t%s\t%d\t1\t%s\t%s\r\n"),
            static_cast<LPCTSTR>(EscapeTabField(wf.roleKey)),
            wf.workflowEnabled ? 1 : 0,
            static_cast<LPCTSTR>(EscapeTabField(wf.defaultTitle)),
            static_cast<LPCTSTR>(EscapeTabField(wf.defaultParam)));
        out += line;

        for (size_t i = 0; i < wf.nodes.size(); ++i)
        {
            const WorkflowNode& n = wf.nodes[i];
            CString nline;
            nline.Format(_T("NODE\t%s\t%d\t%d\t%d\t%s\t%s\t%d\t%d\r\n"),
                static_cast<LPCTSTR>(EscapeTabField(wf.roleKey)),
                n.enabled ? 1 : 0,
                n.hour,
                n.minute,
                static_cast<LPCTSTR>(EscapeTabField(n.title)),
                static_cast<LPCTSTR>(EscapeTabField(n.scriptParam)),
                n.durationMinutes,
                n.returnToDefault ? 1 : 0);
            out += nline;
        }
    }

    return WriteUtf8TextFile(path, out);
}

bool RoleWorkflowStore::HasWorkflow(const CString& roleKey) const
{
    return (m_workflows.find(roleKey) != m_workflows.end());
}

RoleWorkflow RoleWorkflowStore::GetWorkflow(const CString& roleKey) const
{
    std::map<CString, RoleWorkflow>::const_iterator it = m_workflows.find(roleKey);
    if (it != m_workflows.end())
    {
        return it->second;
    }
    RoleWorkflow emptyWf;
    emptyWf.roleKey = roleKey;
    return emptyWf;
}

void RoleWorkflowStore::SetWorkflow(const RoleWorkflow& wf)
{
    if (wf.roleKey.IsEmpty())
    {
        return;
    }
    RoleWorkflow copy = wf;
    SortNodesByTime(copy.nodes);
    m_workflows[copy.roleKey] = copy;
}

void RoleWorkflowStore::RemoveWorkflow(const CString& roleKey)
{
    m_workflows.erase(roleKey);
}

int RoleWorkflowStore::CopyWorkflowToTargets(const CString& srcKey, const std::vector<CString>& targetKeys)
{
    RoleWorkflow src = GetWorkflow(srcKey);
    int copied = 0;
    for (size_t i = 0; i < targetKeys.size(); ++i)
    {
        if (targetKeys[i].IsEmpty() || targetKeys[i] == srcKey)
        {
            continue;
        }
        RoleWorkflow dst = src;
        dst.roleKey = targetKeys[i];
        m_workflows[dst.roleKey] = dst;
        ++copied;
    }
    return copied;
}
