#pragma once
#include "settings.h"
#include <optional>

namespace lc {
inline constexpr wchar_t title[] = L"Laptop Custom";
inline constexpr wchar_t hostClass[] = L"LaptopCustom.Host";
inline constexpr wchar_t windowClass[] = L"LaptopCustom.Settings";
inline constexpr UINT showSettings = WM_APP + 1, trayEvent = WM_APP + 2, refreshEditor = WM_APP + 3;
inline constexpr int toggleId = 101, closeId = 102, openId = 103, disableId = 104, quitId = 105;

inline constexpr UINT executeSelection=WM_APP+15;
struct App {
    std::optional<radial::Entry> queued;
    Settings settings;
    HWND host = nullptr;
    HWND editor = nullptr;
    HWND launcher = nullptr;
    bool tray = false;
    UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    void error(const wchar_t* detail, DWORD code = 0) const;
    void open();
    void closeEditor();
    bool setEnabled(bool value);
    bool startLauncher();
    void stopLauncher();
    bool addTray();
    void removeTray();
    void trayMenu(POINT pt);
};
HWND createEditor(App& app);
HICON appIcon(int pixels);
}
