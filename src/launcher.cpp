#include "app.h"
#include "launcher.h"
#include "desktop.h"
#include "fan.h"
#include <windowsx.h>
#include <memory>
#include <new>

namespace lc {
namespace {
using namespace radial;
enum Clock : UINT_PTR { dwell = 1, animate, change, depart, clearNotice, shellSettled, deviceRefresh };
constexpr UINT visibility = WM_APP + 11;
constexpr int escapeId = 1;
enum class Stage { idle, opening, open, closing, notice };

// Out-of-context callbacks are delivered on the installing UI thread. The
// process has at most one launcher. No input hook or idle polling is needed.
thread_local HWND activeLauncher{};
void CALLBACK changed(HWINEVENTHOOK, DWORD event, HWND, LONG, LONG, DWORD, DWORD) {
    if (activeLauncher) PostMessageW(activeLauncher,visibility,event,0);
}
HWND desktopInsertionPoint(HWND launcher) {
    // Place the launcher immediately above Explorer's desktop surface, while
    // ordinary application windows retain their relative stacking order.
    HWND shell = GetShellWindow();
    HWND surface = shell;
    if (shell && !FindWindowExW(shell,nullptr,L"SHELLDLL_DefView",nullptr)) {
        HWND worker{};
        while ((worker = FindWindowExW(nullptr,worker,L"WorkerW",nullptr))) {
            if (FindWindowExW(worker,nullptr,L"SHELLDLL_DefView",nullptr)) {
                surface = worker;
                break;
            }
        }
    }
    if (!surface) return HWND_BOTTOM;
    HWND above = GetWindow(surface,GW_HWNDPREV);
    if (above==launcher) above = GetWindow(launcher,GW_HWNDPREV);
    if (above && (GetWindowLongPtrW(above,GWL_EXSTYLE)&WS_EX_TOPMOST)) return HWND_TOP;
    return above ? above : HWND_TOP;
}
struct Launcher {
    HWND window, host;
    App& app;
    const Profile& profile;
    HWINEVENTHOOK focusHook{}, minimizeHook{};
    Surface icon, menu;
    std::unique_ptr<Painter> painter;
    POINT anchor{};
    float scale = 1;
    Frame frame;
    Stage stage = Stage::idle;
    Hit pressed{};
    int pending = -1;
    bool motion = true, tracking = false, waiting = false, blocked = false, escape = false;
    ULONGLONG started{}, switched{};
    float closingFrom = 1;
    float pointerRadius = 0;
    const wchar_t* selection{};

#include "device_input.inc"

    Launcher(HWND hwnd, HWND owner) : window(hwnd), host(owner),
        app(*reinterpret_cast<App*>(GetWindowLongPtrW(owner,GWLP_USERDATA))),profile(app.settings.profile) {}
    ~Launcher() {
        activeLauncher = nullptr;
        if (focusHook) UnhookWinEvent(focusHook);
        if (minimizeHook) UnhookWinEvent(minimizeHook);
        KillTimer(window,shellSettled);
        stop();
    }
    bool expanded() const { return stage == Stage::opening || stage == Stage::open; }
    Surface& current() { return stage == Stage::idle ? icon : menu; }
    Hit probe(LPARAM l) {
        const auto& origin = current().origin;
        return hit({(GET_X_LPARAM(l)-origin.x)/scale,(GET_Y_LPARAM(l)-origin.y)/scale},
                   expanded(),frame.category,profile);
    }
    void stop() {
        cancelDrag();KillTimer(window,deviceRefresh);
        for (UINT_PTR id=dwell;id<=clearNotice;++id) KillTimer(window,id);
        if (escape) UnregisterHotKey(window,escapeId);
        if (GetCapture()==window) ReleaseCapture();
        escape = waiting = false;
        pending = -1;
        pressed = {};
        selection = nullptr;
        painter.reset();
    }
    void collapse() {
        stop();
        frame = {};
        stage = Stage::idle;
        pointerRadius = 0;
        SetWindowTextW(window,L"Laptop Custom radial menu");
        icon.present(window,anchor);
        // Release the expanded DIB as well as DirectWrite/Direct2D resources.
        menu.reset();
    }
    bool layout() {
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (!GetMonitorInfoW(MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY),&info)) return false;
        const RECT& work = info.rcWork;
        const LONG shorter = std::min(work.right-work.left,work.bottom-work.top);
        if (shorter <= 0) return false;
        const float dpi=GetDpiForWindow(window)/96.f;
        const float padding=std::max(profile.x,profile.y)+profile.center/2.f;
        scale=std::min(dpi*profile.size/100.f,shorter/(padding+outer+10));
        const auto px=[&](int offset) {return static_cast<LONG>(std::round((offset+profile.center/2.f)*scale));};
        anchor={work.left+px(profile.x),work.bottom-px(profile.y)};
        BOOL effects = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&effects,0);
        SYSTEM_POWER_STATUS status{};
        const bool saving=profile.battery && GetSystemPowerStatus(&status) && status.ACLineStatus==0;
        motion=profile.animate && effects && !saving;
        Painter p(profile);
        if (!icon.resize(scale,margin,margin) || !p.init(true) || !p.draw(icon,scale,{})) return false;
        collapse();
        return icon.present(window,anchor);
    }
    bool desktopActive() const {
        if (app.editor && IsWindowVisible(app.editor) && !IsIconic(app.editor))
            return false;
        return desktopAllowsLauncher(GetForegroundWindow(),window,anchor);
    }
    void place() {
        if (!desktopActive()) {
            ShowWindow(window,SW_HIDE);
            if (stage!=Stage::idle || waiting) collapse();
            tracking = blocked = false;
            return;
        }
        if (IsIconic(window)) ShowWindow(window,SW_SHOWNOACTIVATE);
        SetWindowPos(window,desktopInsertionPoint(window),
                     0,0,0,0,SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    }
    bool init() {
        if (!layout()) return false;
        activeLauncher = window;
        focusHook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,nullptr,
                                    changed,0,0,WINEVENT_OUTOFCONTEXT);
        minimizeHook = SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART,EVENT_SYSTEM_MINIMIZEEND,nullptr,
                                       changed,0,0,WINEVENT_OUTOFCONTEXT);
        if (!focusHook || !minimizeHook) return false;
        place();
        return true;
    }
    void render() {
        if (!painter || !painter->draw(menu,scale,frame) || !menu.present(window,anchor))
            collapse();
    }
    void finish() {
        if (!selection) { collapse(); place(); return; }
        frame = {};
        frame.feedback = selection;
        selection = nullptr;
        stage = Stage::notice;
        SetWindowTextW(window,(std::wstring(L"Preview - ")+frame.feedback).c_str());
        if (!menu.resize(scale,270,margin)) { collapse(); return; }
        render();
        painter.reset();
        if (stage==Stage::notice) SetTimer(window,clearNotice,feedbackMs,nullptr);
    }
    void tick() {
        const auto now = GetTickCount64();
        auto progress = [&](ULONGLONG epoch,int duration) {
            return motion ? std::min(1.f,static_cast<float>(now-epoch)/duration) : 1.f;
        };
        if (stage==Stage::closing) {
            const float t = progress(started,profile.closing);
            if (t>=1) { KillTimer(window,animate); finish(); return; }
            frame.open = closingFrom*(1-ease(t));
        } else if (expanded()) {
            frame.open = ease(progress(started,profile.opening));
            if (frame.open>=1) stage = Stage::open;
            if (frame.category>=0) frame.submenu = ease(progress(switched,profile.submenu));
            if (stage==Stage::open && (frame.category<0 || frame.submenu>=1)) KillTimer(window,animate);
        } else { KillTimer(window,animate); return; }
        render();
    }
    void transition() {
        if (motion && !SetTimer(window,animate,15,nullptr)) motion=false;
        tick();
    }
    void open() {
        if (expanded() || !desktopActive()) return;
        stop();
        painter.reset(new (std::nothrow) Painter(profile));
        if (!painter || !painter->init() || !menu.resize(scale,outer+5,outer+5)) {
            collapse();
            return;
        }
        frame = {};
        stage = Stage::opening;
        started = GetTickCount64();
        // Never take keyboard focus from another application on hover.
        escape = RegisterHotKey(window,escapeId,MOD_NOREPEAT,VK_ESCAPE) != FALSE;
        transition();
    }
    void dismiss(const wchar_t* chosen = nullptr) {
        if (!expanded()) return;
        cancelDrag();KillTimer(window,deviceRefresh);
        if(GetCapture()==window) ReleaseCapture();
        if (escape) UnregisterHotKey(window,escapeId);
        escape = false;
        KillTimer(window,change);
        KillTimer(window,depart);
        pending = -1;
        // Only suppress a new dwell if the pointer is still over the menu.
        // A delayed dismissal fires after WM_MOUSELEAVE and must re-arm immediately.
        blocked = tracking;
        stage = Stage::closing;
        selection = chosen;
        closingFrom = frame.open;
        started = GetTickCount64();
        transition();
    }
    void category(int group) {
        KillTimer(window,change);
        pending = -1;
        if (group == frame.category) return;
        frame.category = group;
        frame.item = -1;
        enterControls();
        SetWindowTextW(window,(std::wstring(L"Laptop Custom - ")+profile.menu[group].label).c_str());
        switched = GetTickCount64();
        transition();
    }
    void leave() {
        tracking = waiting = blocked = false;
        pending = -1;
        KillTimer(window,dwell);
        KillTimer(window,change);
        if (expanded() && dragging==device::Control::none) SetTimer(window,depart,profile.leave,nullptr);
    }
    void move(LPARAM coordinates) {
        if(dragging!=device::Control::none) {drag(coordinates,false);return;}
        const Hit h = probe(coordinates);
        const auto origin = current().origin;
        const Point position{(GET_X_LPARAM(coordinates)-origin.x)/scale,
                             (GET_Y_LPARAM(coordinates)-origin.y)/scale};
        const float distance = std::hypot(position.x,position.y);
        const bool outward = distance > pointerRadius + .25f;
        pointerRadius = distance;
        if (!tracking) {
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,window,0};
            tracking = TrackMouseEvent(&track) != FALSE;
        }
        if (h.zone==Zone::outside) return;
        KillTimer(window,depart);
        if (!expanded()) {
            if (stage==Stage::closing && h.zone==Zone::center && !blocked && !selection)
                collapse();
            if (h.zone==Zone::center && profile.hoverOpen && !waiting && !blocked && stage!=Stage::closing) {
                waiting = true;
                SetTimer(window,dwell,profile.hover,nullptr);
            }
            return;
        }
        if (h.zone!=Zone::category || h.index==frame.category) {
            KillTimer(window,change);
            pending = -1;
        } else if (frame.category<0) {
            category(h.index);
        } else {
            // Crossing an adjacent wedge en route to an outer command should
            // not replace the fan under the pointer.
            const float angle = std::atan2(position.x,-position.y)/radians;
            const float offset = angle-start(frame.category,profile);
            const bool towardSubmenu = outward && offset>=0 && offset<=spread;
            if (pending!=h.index || towardSubmenu) {
                pending = h.index;
                SetTimer(window,change,profile.precision,nullptr);
            }
        }
        const int item = h.zone==Zone::command ? h.index : -1;
        if (frame.item!=item) { frame.item=item; render(); }
    }
    void click(Hit h) {
        if (h.zone==Zone::center) {
            if (expanded()) dismiss();
            else if (profile.clickOpen) open();
        } else if (expanded() && h.zone==Zone::category) {
            category(h.index);
        } else if (expanded() && h.zone==Zone::command) {
            frame.item = h.index;
            const auto& entry=profile.menu[frame.category].items[h.index];
            if(deviceClick(entry)) return;
            if (profile.preview) {
                dismiss(entry.label.c_str());
            } else if (desktopActive() && !app.queued) {
                app.queued=entry;
                collapse();
                if (!PostMessageW(host,executeSelection,0,0)) app.queued.reset();
            }
        }
    }
    void timer(UINT_PTR id) {
        if (id==animate) { tick(); return; }
        if(id==deviceRefresh) {if(hasControls() && desktopActive() && devices) devices->refresh(); else KillTimer(window,id);return;}
        KillTimer(window,id);
        switch (id) {
        case dwell: if (waiting) open(); break;
        case change: if (expanded() && pending>=0) category(pending); break;
        case depart: if (!tracking) dismiss(); break;
        case clearNotice: if (stage==Stage::notice) { collapse(); place(); } break;
        case shellSettled: place(); break;
        }
    }
};

LRESULT CALLBACK radialProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    auto* panel = reinterpret_cast<Launcher*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (msg==WM_CREATE) {
        HWND host = static_cast<HWND>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        panel = new (std::nothrow) Launcher(hwnd,host);
        if (!panel) return -1;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(panel));
        return panel->init() ? 0 : -1;
    }
    if (!panel) return DefWindowProcW(hwnd,msg,w,l);
    switch (msg) {
    case device::updated:
        if(panel->hasControls()) {panel->readDevices();panel->render();}return 0;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_MOUSEMOVE: panel->move(l); return 0;
    case WM_MOUSELEAVE: panel->leave(); return 0;
    case WM_LBUTTONDOWN:
        panel->pressed = panel->probe(l);
        if(panel->beginDrag(panel->pressed,l)) return 0;
        SetCapture(hwnd);
        return 0;
    case WM_LBUTTONUP: {
        if(panel->dragging!=device::Control::none) {
            panel->drag(l,true);if(GetCapture()==hwnd) ReleaseCapture();
            if(panel->probe(l).zone==Zone::outside) panel->leave();return 0;
        }
        const Hit first = panel->pressed, last = panel->probe(l);
        if (GetCapture()==hwnd) ReleaseCapture();
        panel->pressed = {};
        if (first==last) panel->click(last);
        return 0;
    }
    case WM_CAPTURECHANGED: panel->cancelDrag();panel->pressed = {}; return 0;
    case WM_RBUTTONUP:
        if (panel->probe(l).zone==Zone::center) {
            panel->collapse();
            panel->blocked = panel->tracking;
            PostMessageW(panel->host,showSettings,0,0);
        } else panel->dismiss();
        return 0;
    case WM_HOTKEY: if (w==escapeId) panel->dismiss(); return 0;
    case WM_KEYDOWN: if (w==VK_ESCAPE) panel->dismiss(); return 0;
    case WM_TIMER: panel->timer(w); return 0;
    case visibility:
        panel->place();
        if (w==EVENT_SYSTEM_MINIMIZESTART || w==EVENT_SYSTEM_MINIMIZEEND)
            SetTimer(hwnd,shellSettled,350,nullptr);
        return 0;
    case updateVisibility: panel->place(); return 0;
    case WM_SETTINGCHANGE: case WM_DISPLAYCHANGE: case WM_DPICHANGED:
        PostMessageW(hwnd,resetLauncher,0,0); return 0;
    case resetLauncher:
        panel->stop();
        if (!panel->layout()) panel->collapse();
        panel->place();
        return 0;
    case WM_PRINT: case WM_PRINTCLIENT: panel->current().print(reinterpret_cast<HDC>(w)); return 0;
    case WM_CLOSE: panel->dismiss(); return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);
        delete panel;
        break;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
}

HWND createLauncher(HWND host) {
    auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance = instance;
    cls.lpszClassName = launcherClass;
    cls.lpfnWndProc = radialProc;
    cls.hCursor = LoadCursorW(nullptr,IDC_HAND);
    if (!RegisterClassW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    return CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
        launcherClass,L"Laptop Custom radial menu",WS_POPUP,0,0,1,1,nullptr,nullptr,instance,host);
}
}
