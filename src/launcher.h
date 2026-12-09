#pragma once
#include <windows.h>

namespace lc {
inline constexpr wchar_t launcherClass[] = L"LaptopCustom.Radial";
inline constexpr UINT resetLauncher = WM_APP + 10;
inline constexpr UINT updateVisibility = WM_APP + 12;
HWND createLauncher(HWND host);
}
