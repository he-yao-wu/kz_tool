#include "stdafx.h"
#include "GameWindowFinder.h"

BOOL CALLBACK GameWindowFinder::EnumWindowsProc(HWND hwnd, LPARAM lParam)
{
    EnumContext* pCtx = reinterpret_cast<EnumContext*>(lParam);
    if (pCtx == NULL || pCtx->pResults == NULL)
    {
        return FALSE;
    }

    if (!::IsWindowVisible(hwnd))
    {
        return TRUE;
    }

    // 忽略子窗口或工具浮窗
    if (::GetWindow(hwnd, GW_OWNER) != NULL)
    {
        return TRUE;
    }

    DWORD pid = 0;
    ::GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0 || pid == pCtx->selfPid)
    {
        return TRUE;
    }

    TCHAR szTitle[512] = { 0 };
    int titleLen = ::GetWindowText(hwnd, szTitle, _countof(szTitle));
    if (titleLen <= 0)
    {
        return TRUE;
    }

    CString title(szTitle);
    if (!pCtx->titleKeywordLower.IsEmpty())
    {
        CString titleLower = title;
        titleLower.MakeLower();
        if (titleLower.Find(pCtx->titleKeywordLower) == -1)
        {
            return TRUE;
        }
    }

    TCHAR szClass[256] = { 0 };
    ::GetClassName(hwnd, szClass, _countof(szClass));
    CString clsName(szClass);

    if (!pCtx->classNameFilter.IsEmpty())
    {
        if (clsName.CompareNoCase(pCtx->classNameFilter) != 0)
        {
            return TRUE;
        }
    }

    GameWindowInfo info;
    info.hwnd = hwnd;
    info.pid = pid;
    info.title = title;
    info.className = clsName;
    info.assigned = false;

    pCtx->pResults->push_back(info);
    return TRUE;
}

size_t GameWindowFinder::EnumGameWindows(
    const CString& titleKeyword,
    const CString& classNameFilter,
    std::vector<GameWindowInfo>& outWindows)
{
    outWindows.clear();

    EnumContext ctx;
    ctx.titleKeywordLower = titleKeyword;
    ctx.titleKeywordLower.Trim();
    ctx.titleKeywordLower.MakeLower();
    ctx.classNameFilter = classNameFilter;
    ctx.classNameFilter.Trim();
    ctx.selfPid = ::GetCurrentProcessId();
    ctx.pResults = &outWindows;

    ::EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(&ctx));
    return outWindows.size();
}

bool GameWindowFinder::IsWindowAlive(HWND hwnd, DWORD expectedPid)
{
    if (hwnd == NULL || !::IsWindow(hwnd))
    {
        return false;
    }

    if (expectedPid != 0)
    {
        DWORD pid = 0;
        ::GetWindowThreadProcessId(hwnd, &pid);
        if (pid != expectedPid)
        {
            return false;
        }
    }

    return true;
}

void GameWindowFinder::BringWindowToFront(HWND hwnd)
{
    if (hwnd == NULL || !::IsWindow(hwnd))
    {
        return;
    }

    if (::IsIconic(hwnd))
    {
        ::ShowWindow(hwnd, SW_RESTORE);
    }
    ::SetForegroundWindow(hwnd);
}
