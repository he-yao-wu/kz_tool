#pragma once

#include "AccountModel.h"
#include <vector>

class GameWindowFinder
{
public:
    // 枚举所有符合标题关键字（不区分大小写）和可选类名的已打开游戏客户端主窗口
    static size_t EnumGameWindows(
        const CString& titleKeyword,
        const CString& classNameFilter,
        std::vector<GameWindowInfo>& outWindows);

    // 校验窗口句柄是否依然有效且属于原进程
    static bool IsWindowAlive(HWND hwnd, DWORD expectedPid = 0);

    // 将目标游戏窗口置于前台（方便调试/定位窗口）
    static void BringWindowToFront(HWND hwnd);

private:
    struct EnumContext
    {
        CString titleKeywordLower;
        CString classNameFilter;
        DWORD   selfPid;
        std::vector<GameWindowInfo>* pResults;
    };

    static BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam);
};
