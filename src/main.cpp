#include "app.h"
#include "actions.h"
#include "launcher.h"
#include <shellapi.h>
#include <windowsx.h>
#include <objbase.h>

namespace lc {
HICON appIcon(int pixels) {
    return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1),
                                        IMAGE_ICON, pixels, pixels, LR_SHARED));
}

void App::error(const wchar_t* detail, DWORD code) const {
    std::wstring message = detail;
    if (code) {
        wchar_t reason[512]{};
        FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
            code, 0, reason, ARRAYSIZE(reason), nullptr);
        message += L"\n\n" + std::wstring(reason) + L" (" + std::to_wstring(code) + L")";
    }
    MessageBoxW(editor, message.c_str(), title, MB_ICONERROR | MB_OK);
}

void App::open() {
    if (!editor) editor = createEditor(*this);
    if (!editor) {
        error(L"Could not create the settings window.", GetLastError());
        PostQuitMessage(1);
        return;
    }
    ShowWindow(editor, IsIconic(editor) ? SW_RESTORE : SW_SHOW);
    if (launcher) SendMessageW(launcher,updateVisibility,0,0);
    SetForegroundWindow(editor);
    SetFocus(GetDlgItem(editor, toggleId));
}

void App::closeEditor() {
    if (editor) DestroyWindow(editor);
    editor = nullptr;
    if (launcher) SendMessageW(launcher,updateVisibility,0,0);
    // A hidden process is only useful if there is a working way back to it.
    if (!settings.enabled || !tray) PostQuitMessage(0);
}

bool App::addTray() {
    if (tray) return true;
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = host;
    data.uID = 1;
    data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    data.hIcon = appIcon(GetSystemMetrics(SM_CXSMICON));
    data.uCallbackMessage = trayEvent;
    lstrcpyW(data.szTip, L"Laptop Custom \u2014 Open settings");
    if (!Shell_NotifyIconW(NIM_ADD, &data)) return false;
    tray = true;
    data.uVersion = NOTIFYICON_VERSION_4;
    if (!Shell_NotifyIconW(NIM_SETVERSION, &data)) {
        removeTray();
        return false;
    }
    return true;
}

void App::removeTray() {
    if (!tray) return;
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = host;
    data.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &data);
    tray = false;
}

bool App::startLauncher() {
    if (!addTray()) {
        error(L"Windows could not add the tray icon. Try again when Explorer is available.");
        return false;
    }
    if (!launcher) launcher = createLauncher(host);
    if (!launcher) {
        removeTray();
        error(L"Could not create the desktop menu. Try turning it on again.");
        return false;
    }
    return true;
}

void App::stopLauncher() {
    queued.reset();
    if (launcher) DestroyWindow(launcher);
    launcher = nullptr;
    removeTray();
}

bool App::setEnabled(bool value) {
    if (value && !startLauncher()) return false;
    if (DWORD e = settings.save(value)) {
        if (value) stopLauncher();
        error(L"Could not save settings. The previous setting is still active.", e);
        return false;
    }
    if (!value) stopLauncher();
    return true;
}

void App::trayMenu(POINT pt) {
    if (pt.x == -1 && pt.y == -1) GetCursorPos(&pt);
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, openId, L"Open settings");
    SetMenuDefaultItem(menu, openId, FALSE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, disableId, L"Turn off and exit");
    AppendMenuW(menu, MF_STRING, quitId, L"Exit for this session");
    SetForegroundWindow(host);
    const auto command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                                        pt.x, pt.y, 0, host, nullptr);
    DestroyMenu(menu);
    PostMessageW(host, WM_NULL, 0, 0);
    if (command) PostMessageW(host, WM_COMMAND, command, 0);
}

static LRESULT CALLBACK hostProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
        app->host = hwnd;
    }
    if (!app) return DefWindowProcW(hwnd, msg, w, l);
    if (msg && msg == app->taskbarCreated && app->settings.enabled) {
        // Explorer also broadcasts this on some DPI changes with the old icon present.
        app->removeTray();
        if (!app->addTray()) {
            app->stopLauncher();
            app->open();
            app->error(L"The tray icon could not be restored. Closing settings will exit the app.");
        }
        if (app->launcher) PostMessageW(app->launcher, resetLauncher, 0, 0);
        if (app->editor) SendMessageW(app->editor, refreshEditor, 0, 0);
        return 0;
    }
    switch (msg) {
    case executeSelection:
        if (app->queued && app->launcher) {
            const auto entry=*app->queued;
            app->queued.reset();
            auto message=runAction(entry);
            if (!message.empty()) app->error(message.c_str());
        }
        return 0;
    case showSettings: app->open(); return 0;
    case trayEvent:
        if (app->tray) {
            switch (LOWORD(l)) {
            case NIN_SELECT: case NIN_KEYSELECT: app->open(); break;
            case WM_CONTEXTMENU: app->trayMenu({GET_X_LPARAM(w), GET_Y_LPARAM(w)}); break;
            }
        }
        return 0;
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case openId: app->open(); break;
        case disableId: if (app->setEnabled(false)) PostQuitMessage(0); break;
        case quitId: PostQuitMessage(0); break;
        }
        return 0;
    case WM_CLOSE: PostQuitMessage(0); return 0;
    case WM_ENDSESSION: if (w) app->stopLauncher(); return 0;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}

static int run(HINSTANCE module,bool background) {
    App app;
    // Serialize startup so two launches cannot race to create two tray icons.
    const auto name = L"Local\\" + app.settings.instance;
    HANDLE mutex = CreateMutexW(nullptr, FALSE, name.c_str());
    if (!mutex) { app.error(L"Could not start Laptop Custom.", GetLastError()); return 1; }
    const DWORD wait = WaitForSingleObject(mutex, 5000);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
        CloseHandle(mutex);
        app.error(L"Another instance is still starting. Please try again.");
        return 1;
    }
    if (HWND previous = FindWindowW(hostClass, app.settings.instance.c_str())) {
        DWORD pid = 0;
        GetWindowThreadProcessId(previous, &pid);
        if (pid) AllowSetForegroundWindow(pid);
        DWORD error = background || PostMessageW(previous, showSettings, 0, 0) ? ERROR_SUCCESS : GetLastError();
        ReleaseMutex(mutex);
        CloseHandle(mutex);
        if (error) app.error(L"Could not activate the running instance.", error);
        return error ? 1 : 0;
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = hostProc;
    wc.hInstance = module;
    wc.lpszClassName = hostClass;
    if (RegisterClassW(&wc)) {
        CreateWindowExW(WS_EX_TOOLWINDOW, hostClass, app.settings.instance.c_str(),
                        WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, module, &app);
    }
    DWORD startupError = app.host ? ERROR_SUCCESS : GetLastError();
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    if (!app.host) { app.error(L"Could not initialize the app.", startupError); return 1; }
    if (DWORD e = app.settings.load()) {
        const auto message = L"Could not read preferences. The app will exit to protect the existing file. "
                             L"Check this path or rename the file to reset it:\n\n" + app.settings.file;
        app.error(message.c_str(), e);
        DestroyWindow(app.host);
        return 1;
    }
    if (app.settings.enabled) app.startLauncher();
    if (!background || (app.settings.enabled && !app.launcher)) app.open();
    else if(!app.launcher) PostQuitMessage(0);
    MSG msg{};
    int status;
    while ((status = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        if (app.editor && (msg.hwnd == app.editor || IsChild(app.editor, msg.hwnd))) {
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
                SendMessageW(app.editor,WM_CLOSE,0,0);
                continue;
            }
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN) {
                wchar_t cls[32]{};GetClassNameW(GetFocus(),cls,32);
                if(!lstrcmpiW(cls,L"BUTTON")) {SendMessageW(GetFocus(),BM_CLICK,0,0);continue;}
            }
            if (IsDialogMessageW(app.editor, &msg)) continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    app.stopLauncher();
    if (app.editor) DestroyWindow(app.editor);
    DestroyWindow(app.host);
    return status < 0 ? 1 : static_cast<int>(msg.wParam);
}
}

int WINAPI wWinMain(HINSTANCE module, HINSTANCE, PWSTR args, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 1;
    int result=lc::run(module,!lstrcmpiW(args,L"--background"));
    CoUninitialize();
    return result;
}
