#pragma once
#include <windows.h>

namespace lc {
inline bool isDesktopSurface(HWND window) {
    const HWND shell = GetShellWindow();
    if (!window || !shell) return false;
    if (window==shell || window==GetDesktopWindow()) return true;
    DWORD windowPid{}, shellPid{};
    GetWindowThreadProcessId(window,&windowPid);
    GetWindowThreadProcessId(shell,&shellPid);
    wchar_t name[48]{};
    GetClassNameW(window,name,ARRAYSIZE(name));
    return windowPid==shellPid && !lstrcmpW(name,L"WorkerW") &&
           FindWindowExW(window,nullptr,L"SHELLDLL_DefView",nullptr);
}

inline bool desktopAllowsLauncher(HWND foreground, HWND launcher, POINT anchor) {
    if (isDesktopSurface(foreground)) return true;
    if (!foreground || !IsIconic(foreground)) return false;
    // Show Desktop can leave a minimized window as the reported foreground.
    // Check the actual surface under the hub before making the launcher visible.
    HWND surface = WindowFromPoint(anchor);
    return (launcher && surface==launcher) || isDesktopSurface(GetAncestor(surface,GA_ROOT));
}
}
