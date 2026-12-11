#include "app.h"
#include "actions.h"
#include "device.h"
#include "launcher.h"
#include "radial.h"
#include <shellapi.h>
#include <shldisp.h>
#include <wtsapi32.h>
#include <psapi.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

using namespace lc;
namespace fs = std::filesystem;

namespace {
void check(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}
bool sessionUnlocked() {
    DWORD bytes{};
    LPWSTR raw{};
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE,WTS_CURRENT_SESSION,
                                     WTSSessionInfoEx,&raw,&bytes)) return false;
    auto info = reinterpret_cast<WTSINFOEXW*>(raw);
    const bool unlocked = bytes>=sizeof(WTSINFOEXW) && info->Level==1 &&
        info->Data.WTSInfoExLevel1.SessionFlags==WTS_SESSIONSTATE_UNLOCK;
    WTSFreeMemory(raw);
    return unlocked;
}
template<class F> void until(F test, const char* why) {
    for (int n = 0; n < 250; ++n) {
        MSG message{};
        while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (test()) return;
        Sleep(20);
    }
    throw std::runtime_error(why);
}
struct Process {
    PROCESS_INFORMATION pi{};
    explicit Process(const wchar_t* exe) {
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        check(CreateProcessW(exe, nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi),
              "Could not start test process");
        CloseHandle(pi.hThread);
    }
    Process(const Process&) = delete;
    ~Process() {
        // Only ever terminate our own child after a failed test.
        if (WaitForSingleObject(pi.hProcess,0) == WAIT_TIMEOUT) {
            TerminateProcess(pi.hProcess,1);
            WaitForSingleObject(pi.hProcess,2000);
        }
        CloseHandle(pi.hProcess);
    }
    void exited() const {
        DWORD code = 1;
        check(WaitForSingleObject(pi.hProcess,5000) == WAIT_OBJECT_0 &&
              GetExitCodeProcess(pi.hProcess,&code) && !code, "Expected a clean exit");
    }
    HWND window(const wchar_t* cls) const {
        HWND hwnd = nullptr;
        while ((hwnd = FindWindowExW(nullptr,hwnd,cls,nullptr))) {
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd,&pid);
            if (pid == pi.dwProcessId) return hwnd;
        }
        return nullptr;
    }
    HWND editor() const {
        HWND w{};
        until([&] { w = window(windowClass); return w && IsWindowVisible(w) && !IsIconic(w) && GetDlgItem(w,closeId); },
              "Missing visible settings window");
        return w;
    }
    void resident() const {
        until([&] { return !window(windowClass); }, "Editor should have been destroyed");
        check(WaitForSingleObject(pi.hProcess,150) == WAIT_TIMEOUT && window(hostClass),
              "Expected one resident tray instance");
    }
    void measure(const char* phase) const {
        Sleep(1200); // Let editor teardown and foreground notifications settle.
        PROCESS_MEMORY_COUNTERS_EX m{};
        m.cb = sizeof(m);
        check(GetProcessMemoryInfo(pi.hProcess, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),
                                  sizeof(m)) != FALSE, "Cannot measure memory");
        std::vector<ULONG_PTR> pages(65536);
        check(QueryWorkingSet(pi.hProcess,pages.data(),static_cast<DWORD>(pages.size()*sizeof(ULONG_PTR))) != FALSE,
              "Could not read working set");
        auto* info = reinterpret_cast<PSAPI_WORKING_SET_INFORMATION*>(pages.data());
        ULONG_PTR priv = 0;
        for (ULONG_PTR i = 0; i < info->NumberOfEntries; ++i)
            if (!info->WorkingSetInfo[i].Shared) ++priv;
        SYSTEM_INFO system{};
        GetSystemInfo(&system);
        auto ticks = [&]() {
            FILETIME start{},end{},kernel{},user{};
            check(GetProcessTimes(pi.hProcess,&start,&end,&kernel,&user) != FALSE, "Cannot measure CPU time");
            auto value = [](FILETIME ft) {return (static_cast<ULONGLONG>(ft.dwHighDateTime)<<32) + ft.dwLowDateTime;};
            return value(kernel)+value(user);
        };
        auto initial = ticks();
        Sleep(1500);
        std::printf("%s: %.2f MiB private working set, %.2f MiB total working set, %.2f MiB private commit, %.2f ms CPU over 1.5 seconds\n",
                    phase, priv*system.dwPageSize/1048576.0, m.WorkingSetSize/1048576.0,
                    m.PrivateUsage/1048576.0, (ticks()-initial)/10000.0);
    }
};
DWORD_PTR send(HWND hwnd, UINT msg, WPARAM w = 0, LPARAM l = 0) {
    DWORD_PTR result = 0;
    if(!hwnd || !SendMessageTimeoutW(hwnd,msg,w,l,SMTO_ABORTIFHUNG|SMTO_BLOCK,3000,&result)) {
        std::fprintf(stderr,"Window did not respond: hwnd=%p msg=%u control=%d error=%lu\n",static_cast<void*>(hwnd),msg,GetDlgCtrlID(hwnd),GetLastError());
        throw std::runtime_error("Window did not respond");
    }
    return result;
}
void state(HWND window, bool expected) {
    check(send(GetDlgItem(window,toggleId),BM_GETCHECK) == (expected ? BST_CHECKED : BST_UNCHECKED),
          "Unexpected toggle state");
}
void click(HWND window, int id) {
    HWND control{};
    until([&]{control=GetDlgItem(window,id);return control!=nullptr;},"Missing button");
    send(control,BM_CLICK);
}

void snapshot(HWND hwnd, const wchar_t* name) {
    RECT rc{};
    GetClientRect(hwnd,&rc);
    const auto w = rc.right, h = rc.bottom;
    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = h;
    bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biPlanes = 1;
    void* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&pixels,nullptr,0);
    check(bitmap != nullptr,"Could not allocate snapshot");
    HGDIOBJ old = SelectObject(dc,bitmap);
    check(PrintWindow(hwnd,dc,PW_CLIENTONLY | PW_RENDERFULLCONTENT) != FALSE, "Could not capture window");
    GdiFlush();
    BITMAPFILEHEADER file{};
    file.bfType = 0x4d42;
    file.bfOffBits = sizeof(file)+sizeof(BITMAPINFOHEADER);
    file.bfSize = file.bfOffBits+w*h*4;
    std::ofstream stream(fs::path(name),std::ios::binary);
    stream.write(reinterpret_cast<const char*>(&file),sizeof(file));
    stream.write(reinterpret_cast<const char*>(&bi.bmiHeader),sizeof(BITMAPINFOHEADER));
    stream.write(static_cast<const char*>(pixels),w*h*4);
    SelectObject(dc,old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    check(stream.good(),"Could not save test capture");
}

RECT bounds(HWND w) {
    RECT rc{};
    check(GetWindowRect(w,&rc)!=FALSE,"Missing window");
    return rc;
}

constexpr int testLeft=100;
void verifyAnchor(HWND w) {
    RECT work{};
    check(SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0)!=FALSE,"Missing work area");
    auto rc = bounds(w);
    float scale = radial::fit(static_cast<float>(GetDpiForWindow(w)),
                              static_cast<float>(std::min(work.right-work.left,work.bottom-work.top)));
    auto pad = static_cast<LONG>(std::round(radial::inset*scale));
    check(rc.left>=work.left && rc.bottom<=work.bottom &&
          (rc.left+rc.right)/2 == work.left+static_cast<LONG>(std::round((testLeft+26)*scale)) && (rc.top+rc.bottom)/2 == work.bottom-pad,
          "Unexpected icon anchor");
    check((GetWindowLongPtrW(w,GWL_EXSTYLE)&WS_EX_NOACTIVATE)!=0,"Hover should not take focus");
}

class ShowDesktop {
    IShellDispatch4* shell{};
    bool shown = false;
public:
    ShowDesktop() {
        check(SUCCEEDED(CoCreateInstance(__uuidof(Shell),nullptr,CLSCTX_INPROC_SERVER,
              IID_PPV_ARGS(&shell))),"Cannot access Explorer Show desktop");
        shown = SUCCEEDED(shell->MinimizeAll());
        // Some foreground applications retain focus after Explorer minimizes
        // other windows. Select Explorer's real desktop for this test case.
        Sleep(300);
        SetForegroundWindow(GetShellWindow());
    }
    void restore() {
        if (shown) shell->UndoMinimizeALL();
        shown = false;
    }
    ~ShowDesktop() {
        if (shown) shell->UndoMinimizeALL();
        shell->Release();
    }
};

void pointerTest(const Process& app) {
    using namespace radial;
    HWND icon = app.window(launcherClass);
    verifyAnchor(icon);
    const auto idleBounds = bounds(icon);
    const POINT center{(idleBounds.left+idleBounds.right)/2,(idleBounds.top+idleBounds.bottom)/2};
    const float scale = GetDpiForWindow(icon)/96.f;
    struct Cursor {
        POINT saved{}, last{};
        Cursor() { GetCursorPos(&saved); last=saved; }
        void move(POINT next) {
            check(sessionUnlocked(),"Desktop locked, ending pointer test");
            POINT current{};
            GetCursorPos(&current);
            check(current.x==last.x && current.y==last.y,"Pointer moved by user, ending test");
            check(SetCursorPos(next.x,next.y)!=FALSE,"Could not position test cursor");
            last = next;
        }
        ~Cursor() {
            POINT current{};
            GetCursorPos(&current);
            if (current.x==last.x && current.y==last.y) SetCursorPos(saved.x,saved.y);
        }
    } cursor;
    auto at = [&](float radius,float degrees) {
        auto p = polar(radius,degrees);
        return POINT{center.x+static_cast<LONG>(std::round(p.x*scale)),
                     center.y+static_cast<LONG>(std::round(p.y*scale))};
    };
    auto local = [&](POINT pt) {
        check(ScreenToClient(icon,&pt)!=FALSE,"Cannot map cursor");
        return MAKELPARAM(pt.x,pt.y);
    };
    auto big = [&] { auto r=bounds(icon); return r.bottom-r.top>300*scale; };
    auto collapsed = [&] { auto r=bounds(icon); return EqualRect(&r,&idleBounds)!=FALSE; };
    if (GetForegroundWindow()==app.editor())
        until([&] {return !IsWindowVisible(icon);},"Launcher appeared over settings");
    send(app.editor(),WM_CLOSE);
    app.resident();
    ShowDesktop desktop;
    Sleep(500);
    if (!IsWindowVisible(icon) || WindowFromPoint(center)!=icon) {
        // Give the real wallpaper focus. Only click a verified Explorer
        // desktop child, never an app, taskbar, notification or the launcher.
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
        DWORD shellPid{};
        GetWindowThreadProcessId(GetShellWindow(),&shellPid);
        auto wallpaper = [&](POINT pt) {
            HWND under = WindowFromPoint(pt);
            DWORD pid{};
            GetWindowThreadProcessId(under,&pid);
            if (pid!=shellPid) return false;
            HWND root = GetAncestor(under,GA_ROOT);
            wchar_t cls[48]{};
            GetClassNameW(root,cls,ARRAYSIZE(cls));
            return root==GetShellWindow() || (!lstrcmpW(cls,L"WorkerW") &&
                   FindWindowExW(root,nullptr,L"SHELLDLL_DefView",nullptr));
        };
        bool focused = false;
        for (int x=9;x>=1 && !focused;--x) for (int y=2;y<=8 && !focused;y+=2) {
            POINT pt{work.left+(work.right-work.left)*x/10,work.top+(work.bottom-work.top)*y/10};
            if (!wallpaper(pt)) continue;
            cursor.move(pt);
            if (!wallpaper(pt)) continue;
            INPUT clicks[2]{};
            clicks[0].type=clicks[1].type=INPUT_MOUSE;
            clicks[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;
            clicks[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
            check(SendInput(2,clicks,sizeof(INPUT))==2,"Could not focus Explorer desktop");
            focused=true;
        }
    }
    Sleep(100);
    if (!IsWindowVisible(icon) || WindowFromPoint(center)!=icon) {
        for (auto candidate : {GetForegroundWindow(),GetShellWindow(),WindowFromPoint(center),icon,GetWindow(icon,GW_HWNDPREV)}) {
            wchar_t name[100]{};
            GetClassNameW(candidate,name,ARRAYSIZE(name));
            std::fprintf(stderr,"Desktop check HWND %p class %ls visible %d minimized %d\n",
                         static_cast<void*>(candidate),name,IsWindowVisible(candidate),IsIconic(candidate));
        }
    }
    until([&] {return IsWindowVisible(icon) && WindowFromPoint(center)==icon;},
          "Desktop icon not reachable after Show desktop");
    auto initial = GetForegroundWindow();
    cursor.move(center);
    until(big,"Center hover did not open the fan");
    Sleep(openMs+75);
    HWND focused = GetForegroundWindow();
    DWORD foregroundPid{};
    GetWindowThreadProcessId(focused,&foregroundPid);
    check(foregroundPid!=app.pi.dwProcessId,"Hover activated Laptop Custom");
    if (focused!=initial)
        check(focused==GetShellWindow() || IsIconic(initial),"Unexpected foreground change on hover");
    check(WindowFromPoint(at(570,45))!=icon,"Transparent space blocked another window");
    check(!app.window(windowClass),"Settings reopened during hover");
    HWND other = CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"App switch test",
        WS_POPUP|WS_VISIBLE|SS_CENTER|SS_NOTIFY,300,230,230,80,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    check(other!=nullptr,"Cannot create app switch fixture");
    SetForegroundWindow(other);
    if (GetForegroundWindow()!=other) {
        RECT area=bounds(other);
        POINT spot{area.right-15,area.top+15};
        cursor.move(spot);
        if (WindowFromPoint(spot)==other) {
            INPUT clicks[2]{};
            clicks[0].type=clicks[1].type=INPUT_MOUSE;
            clicks[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;
            clicks[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
            SendInput(2,clicks,sizeof(INPUT));
        }
    }
    Sleep(200);
    std::printf("App switch: fixture active=%d, icon visible=%d, collapsed=%d\n",
                GetForegroundWindow()==other,IsWindowVisible(icon),collapsed());
    until([&] {return GetForegroundWindow()==other && !IsWindowVisible(icon) && collapsed();},
          "Switching apps did not hide and collapse the open fan");
    DestroyWindow(other);
    SetForegroundWindow(GetShellWindow());
    until([&] {return IsWindowVisible(icon) && WindowFromPoint(center)==icon;},
          "Desktop icon did not return with settings closed");
    cursor.move(at(140,45));
    Sleep(90);
    cursor.move(center);
    until(big,"Hover failed after switching back to desktop");
    Sleep(openMs+60);
    std::puts("PASS With settings closed, desktop hover opens, app switch hides and desktop return restores");
    cursor.move(at(160,step*2.5f));
    Sleep(subMs+switchMs+90);
    auto cmd = at(335,start(2)+pitch(2)*1.5f);
    check(WindowFromPoint(cmd)==icon,"Outer Windows wedge missing");
    cursor.move(cmd);
    Sleep(75);
    snapshot(icon,L"hover.bmp");
    send(icon,WM_LBUTTONDOWN,MK_LBUTTON,local(cmd));
    send(icon,WM_LBUTTONUP,0,local(cmd));
    until([&] {auto r=bounds(icon); return !big() && r.right-r.left>200*scale;},
          "No selection feedback");
    wchar_t caption[128]{};
    GetWindowTextW(icon,caption,ARRAYSIZE(caption));
    check(!lstrcmpW(caption,L"Preview - Clipboard"),"Wrong command selected");
    snapshot(icon,L"selection.bmp");
    until(collapsed,"Selection did not collapse");
    cursor.move(center);
    until(big,"Hub did not reopen");
    Sleep(openMs+60);
    cursor.move(at(140,step*.5f));
    Sleep(subMs+90);
    check(WindowFromPoint(at(330,5))==icon,"Apps submenu missing");
    // Cross the next wedge gradually while aiming outward at the last app.
    for (int n=0;n<24;++n) {
        cursor.move(at(141.f+5.f*n,9.f+1.25f*n));
        Sleep(20);
    }
    GetWindowTextW(icon,caption,ARRAYSIZE(caption));
    check(!lstrcmpW(caption,L"Laptop Custom - Apps"),"Diagonal motion changed categories");
    cursor.move(at(140,step*(groupCount-.5f)));
    Sleep(subMs+switchMs+100);
    check(WindowFromPoint(at(330,85))==icon && WindowFromPoint(at(330,5))!=icon,
          "Hover did not switch submenus");
    cursor.move(at(570,45));
    until(collapsed,"Leaving the fan did not collapse it");
    cursor.move(center);
    until(big,"Third hover failed");
    send(icon,WM_HOTKEY,1,MAKELPARAM(0,VK_ESCAPE));
    until(collapsed,"Escape did not collapse");
    Sleep(hoverMs+70);
    check(collapsed(),"Escape immediately reopened under the cursor");
    cursor.move(at(150,45));
    send(icon,WM_RBUTTONUP,0,local(center));
    state(app.editor(),true);
    until([&] {return !IsWindowVisible(icon);},"Settings did not hide launcher");
    std::puts("PASS Real hover, no focus theft, submenu switch, preview, leave, Escape, right-click settings");
}

void fullscreenTest(const Process& app) {
    HWND launcher = app.window(launcherClass);
    MONITORINFO display{};
    display.cbSize = sizeof(display);
    check(GetMonitorInfoW(MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY),&display)!=FALSE,
          "Cannot query primary monitor");
    const auto screen = display.rcMonitor;
    // The launcher must stay hidden in each state of a real external window.
    HWND other = CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"Laptop Custom fullscreen test",
        WS_POPUP|WS_VISIBLE|SS_CENTER,LONG(screen.right/2),LONG(screen.bottom/2),220,100,
        nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    check(other!=nullptr,"Cannot create fullscreen test window");
    struct ScopedWindow { HWND w; ~ScopedWindow() { DestroyWindow(w); } } cleanup{other};
    SetForegroundWindow(other);
    until([&] {return GetForegroundWindow()==other;},"Test window could not take focus");
    Sleep(120);
    until([&] {return !IsWindowVisible(launcher);},"Launcher visible over ordinary window");
    SetWindowPos(other,HWND_TOP,screen.left,screen.top,screen.right-screen.left,
                 screen.bottom-screen.top,SWP_NOACTIVATE);
    until([&] {return !IsWindowVisible(launcher);},"Fullscreen did not hide the launcher");
    SetWindowPos(other,HWND_TOP,screen.right/2,screen.bottom/2,220,100,SWP_NOACTIVATE);
    Sleep(100);
    check(!IsWindowVisible(launcher),"Launcher returned while app was foreground");
    std::puts("PASS Desktop-only launcher remains hidden for ordinary and fullscreen apps");
}

#include "device_ui.inc"
void desktopSwitch(const Process& app) {
    HWND icon = app.window(launcherClass);
    RECT initial=bounds(icon);
    POINT center{(initial.left+initial.right)/2,(initial.top+initial.bottom)/2};
    send(app.editor(),WM_CLOSE);
    app.resident();
    ShowDesktop desktop;
    Sleep(400);
    auto describe=[&](const char* key,HWND h){wchar_t cls[80]{};GetClassNameW(h,cls,80);
        std::printf("%s %p %ls visible=%d minimized=%d\n",key,(void*)h,cls,IsWindowVisible(h),IsIconic(h));};
    describe("Foreground",GetForegroundWindow());describe("At center",WindowFromPoint(center));describe("Test icon",icon);
    until([&]{return IsWindowVisible(icon) && WindowFromPoint(center)==icon;},
          "Icon unavailable on the exposed desktop after closing settings");
    const auto point=MAKELPARAM((initial.right-initial.left)/2,(initial.bottom-initial.top)/2);
    send(icon,WM_LBUTTONDOWN,MK_LBUTTON,point);
    send(icon,WM_LBUTTONUP,0,point);
    until([&]{auto r=bounds(icon);return r.right-r.left>250;},
          "The desktop fan did not open");
    Sleep(200);
    check(!app.window(windowClass),"Opening the fan restored settings");
    std::puts("PASS Live desktop icon and open radial menu with settings closed");
    testDeviceControls(icon,center);
    desktop.restore();
    Sleep(650);
    HWND restored=GetForegroundWindow();
    wchar_t observed[96]{};
    GetClassNameW(restored,observed,ARRAYSIZE(observed));
    std::printf("After restore: class=%ls, minimized=%d, visible launcher=%d\n",
              observed,IsIconic(restored),IsWindowVisible(icon));
    until([&]{return GetForegroundWindow()!=GetShellWindow() && !IsWindowVisible(icon);},
          "Returning to another app did not hide the launcher");
    auto closed=bounds(icon);
    check(EqualRect(&initial,&closed)!=FALSE,"Hidden fan did not reset to icon size");
    ShowDesktop again;
    until([&]{return IsWindowVisible(icon) && WindowFromPoint(center)==icon;},
          "Returning to desktop did not restore the launcher");
    std::puts("PASS App switch hid and collapsed the fan, return to desktop restored it");
    send(icon,WM_RBUTTONUP,0,point);
    state(app.editor(),true);
    until([&]{return !IsWindowVisible(icon);},"Launcher visible above settings");
    again.restore();
    send(app.window(hostClass),showSettings);
}

void testAppPicker(const Process& app, HWND editor, Settings& config) {
    constexpr int add=244, replace=245, search=471, list=472, apply=210;
    auto openPicker=[&](int button){
        click(editor,button);
        HWND picker{};
        until([&]{picker=app.window(L"#32770");return picker && IsWindowEnabled(GetDlgItem(picker,IDOK)) && GetDlgItem(picker,list) &&
            send(GetDlgItem(picker,list),LB_GETCOUNT)>0;},"No installed applications in picker");
        return picker;
    };
    auto picker=openPicker(add);
    auto searchBox=GetDlgItem(picker,search);
    send(searchBox,WM_SETTEXT,0,reinterpret_cast<LPARAM>(L"___LaptopCustom_NoSuchApp___"));
    check(send(GetDlgItem(picker,list),LB_GETCOUNT)==0 && !IsWindowEnabled(GetDlgItem(picker,IDOK)),
        "Empty search should disable Choose");
    click(picker,IDCANCEL);
    until([&]{return !app.window(L"#32770");},"Cancel did not close picker");
    picker=openPicker(add);
    auto listBox=GetDlgItem(picker,list);
    auto firstNameLength=send(listBox,LB_GETTEXTLEN,0);
    std::vector<wchar_t> name(firstNameLength+1);
    send(listBox,LB_GETTEXT,0,reinterpret_cast<LPARAM>(name.data()));
    send(GetDlgItem(picker,search),WM_SETTEXT,0,reinterpret_cast<LPARAM>(name.data()));
    check(send(listBox,LB_GETCOUNT)>0,"Search did not find a listed app");
    click(picker,IDOK);
    auto waitForLabel=[&](const wchar_t* expected) {
        until([&]{
            wchar_t caption[64]{};
            HWND field=GetDlgItem(editor,235);
            return field && SendMessageW(field,WM_GETTEXT,64,reinterpret_cast<LPARAM>(caption)) &&
                caption==std::wstring(expected).substr(0,36) && GetDlgItem(editor,apply);
        },"Selected app did not appear in editor");
    };
    waitForLabel(name.data());
    PostMessageW(editor,WM_COMMAND,MAKEWPARAM(apply,BN_CLICKED),0);
    until([&]{return !config.load() && config.profile.menu[0].count()==6;},"Added app did not persist");
    auto original=config.profile.menu[0].items.back();
    check(original.kind==radial::Kind::Installed && !original.target.empty(),"Wrong installed app kind");
    picker=openPicker(replace);listBox=GetDlgItem(picker,list);
    const auto count=send(listBox,LB_GETCOUNT);
    check(count>1,"Expected multiple installed apps");
    std::vector<wchar_t> nextName(send(listBox,LB_GETTEXTLEN,count-1)+1);
    send(listBox,LB_GETTEXT,count-1,reinterpret_cast<LPARAM>(nextName.data()));
    send(listBox,LB_SETCURSEL,count-1);
    click(picker,IDOK);
    waitForLabel(nextName.data());
    PostMessageW(editor,WM_COMMAND,MAKEWPARAM(apply,BN_CLICKED),0);
    until([&]{return !config.load() && config.profile.menu[0].count()==6 &&
        config.profile.menu[0].items.back().target!=original.target;},"Replacement did not persist");
    std::printf("PASS Search, no-match, cancel, add, replace and save using %llu Windows apps\n",
        static_cast<unsigned long long>(count));
}
#include "modes_ui.inc"
#include "section_resets.inc"
void exercise(const wchar_t* exe, Settings& config, bool pointer, bool switches) {
    check(!config.load() && !config.enabled, "First launch must default to off");
    {
        Process first(exe);
        HWND win = first.editor();
        state(win,false);
        check(!first.window(launcherClass),"Launcher present while Off");
        snapshot(win,L"off.bmp");
        testAppPicker(first,win,config);
        testModeEditor(win,config);
        click(win,201);
        until([&]{return GetDlgItem(win,251)!=nullptr;},"Themes page missing");
        click(win,251);
        until([&]{wchar_t label[64]{};auto mark=GetDlgItem(win,260);
            return mark && send(mark,WM_GETTEXT,64,reinterpret_cast<LPARAM>(label)) && !lstrcmpW(label,L"Straw hat") && GetDlgItem(win,210);},"Straw hat missing from preview");
        click(win,210);
        until([&]{return !config.load() && config.profile.theme==1;},"Straw Hat theme did not save");
        snapshot(win,L"themes.bmp");
        if(pointer) {
            click(win,204);
            until([&]{return GetDlgItem(win,336)!=nullptr;},"Preferences missing");
            click(win,336);
            PostMessageW(win,WM_COMMAND,MAKEWPARAM(210,BN_CLICKED),0);
            until([&]{return !config.load() && config.profile.preview;},"Preview mode did not save");
        }
        std::puts("PASS Straw Hat theme selected and applied through the editor");
        send(win,WM_CLOSE);
        first.exited();
        check(!first.window(hostClass), "Host remained after close");
        std::puts("PASS Off + X closes the entire process");
    }
    config.profile.x=testLeft;
    if(switches) config.profile.preview=true; // Never toggle real radios during UI tests.
    check(!config.apply(config.profile),"Could not position isolated test launcher");
    {
        Process app(exe);
        HWND win = app.editor();
        click(win,toggleId);
        state(win,true);
        check(!config.load() && config.enabled,"On was not saved");
        verifyAnchor(app.window(launcherClass));
        if (pointer || switches) {
            if (pointer) pointerTest(app); else desktopSwitch(app);
            if (pointer) fullscreenTest(app);
            win = app.editor();
        }
        snapshot(win,L"on.bmp");
        HWND host = app.window(hostClass);
        check(host != nullptr,"Host missing");
        click(win,closeId);
        app.resident();
        verifyAnchor(app.window(launcherClass));
        app.measure("Icon and tray, first close");
        send(host,RegisterWindowMessageW(L"TaskbarCreated"));
        send(host,trayEvent,0,MAKELPARAM(NIN_SELECT,1));
        win = app.editor();
        state(win,true);
        std::puts("PASS On + close leaves the desktop icon and tray. Tray activation restores settings");
        send(win,WM_CLOSE);
        app.resident();
        Process duplicate(exe);
        duplicate.exited();
        win = app.editor();
        state(win,true);
        check(app.window(hostClass)==host,"Second launch replaced the original host");
        std::puts("PASS Second launch reopens the existing process");
        for (int i=0; i<10; ++i) {
            send(win,WM_CLOSE);
            app.resident();
            if (i==9) app.measure("Icon and tray, after 10 reopen cycles");
            send(host,trayEvent,0,MAKELPARAM(NIN_KEYSELECT,1));
            win = app.editor();
        }
        click(win,toggleId);
        state(win,false);
        check(!config.load() && !config.enabled,"Off was not saved");
        check(IsWindowVisible(win), "Off must leave editor open");
        check(!app.window(launcherClass),"Off left the desktop launcher alive");
        click(win,closeId);
        app.exited();
        std::puts("PASS Repeated reopen, toggle off, then exit without a resident process");
    }
    {
        Process app(exe);
        HWND win = app.editor();
        state(win,false);
        click(win,toggleId);
        send(win,WM_CLOSE);
        app.resident();
        send(app.window(hostClass),WM_COMMAND,quitId);
        app.exited();
        check(!config.load() && config.enabled,"Session exit should preserve On");
        std::puts("PASS Exit for this session preserves On");
    }
    {
        Process app(exe);
        HWND win = app.editor();
        state(win,true);
        send(win,WM_CLOSE);
        app.resident();
        send(app.window(hostClass),WM_COMMAND,disableId);
        app.exited();
        check(!config.load() && !config.enabled,"Turn off and exit should save Off");
        std::puts("PASS Turn off and exit saves Off and terminates");
    }
    {
        auto profile=config.profile;
        profile.menu[1].items[1]={L"Docs",L"%USERPROFILE%\\Documents",L"My folder",radial::Kind::Folder,0x123456,L"F"};
        profile.themes[1].light=0xface00;
        profile.x=31;profile.hover=120;profile.animate=false;
        auto path=config.directory+L"\\export.json";
        check(!writeProfile(path,profile,false),"Export failed");
        radial::Profile imported;bool on=true;
        check(!readProfile(path,imported,on) && !on && imported.theme==1 &&
            imported.menu[1].items[1].accent==0x123456 && imported.menu[1].items[1].label==L"Docs" &&
            imported.themes[1].light==0xface00 && imported.x==31 && imported.hover==120 && !imported.animate,
            "Edited profile did not round trip");
        fs::remove(path);
        auto fixture=fs::absolute(L"Release/LifecycleTests.exe");
        if(!fs::exists(fixture)) fixture=fs::absolute(L"LifecycleTests.exe");
        check(fs::exists(fixture),"Missing action fixture");
        auto eventName=L"Local\\LaptopCustom.ActionTest."+std::to_wstring(GetCurrentProcessId());
        HANDLE signal=CreateEventW(nullptr,TRUE,FALSE,eventName.c_str());
        check(signal && SetEnvironmentVariableW(L"LAPTOP_CUSTOM_TEST_EVENT",eventName.c_str()),"Cannot prepare action fixture");
        auto error=runAction({L"Test launch",fixture.wstring(),{},radial::Kind::Program});
        check(error.empty() && WaitForSingleObject(signal,5000)==WAIT_OBJECT_0,"App launch action failed");
        CloseHandle(signal);SetEnvironmentVariableW(L"LAPTOP_CUSTOM_TEST_EVENT",nullptr);
        std::puts("PASS Edited profile export/import and real app launch");
    }
    HANDLE locked = CreateFileW(config.file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,
                                OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    check(locked!=INVALID_HANDLE_VALUE,"Could not lock preference file");
    const DWORD saveError = config.save(true);
    CloseHandle(locked);
    check(saveError && !config.enabled && !config.load() && !config.enabled,"Failed save damaged settings");
    std::ofstream(fs::path(config.file)) << "{\"radialMenuEnabled\":true,\"future\":1}";
    check(config.load()==ERROR_INVALID_DATA && !config.enabled, "Unsupported schema accepted");
    std::puts("PASS Write failure preserves settings and invalid input is rejected");
}
}
int wmain(int argc, wchar_t** argv) {
    if(argc==1) {
        wchar_t eventName[128]{};
        if(GetEnvironmentVariableW(L"LAPTOP_CUSTOM_TEST_EVENT",eventName,128) && !wcsncmp(eventName,L"Local\\LaptopCustom.ActionTest.",28)) {
            HANDLE signal=OpenEventW(EVENT_MODIFY_STATE,FALSE,eventName);
            if(signal) {SetEvent(signal);CloseHandle(signal);return 0;}
        }
    }
    if (argc != 2 && !(argc==3 && (!lstrcmpW(argv[2],L"--pointer") || !lstrcmpW(argv[2],L"--switch")))) return 2;
    if (argc==3 && !sessionUnlocked()) {
        std::fputs("Pointer test requires an unlocked desktop.\n",stderr);
        return 2;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HRESULT init = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if (FAILED(init)) return 1;
    struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
    const auto root = fs::current_path() / (L"test-profile-" + std::to_wstring(GetCurrentProcessId()));
    try {
        check(fs::create_directory(root),"Could not create isolated test profile");
        check(SetEnvironmentVariableW(L"LOCALAPPDATA",root.c_str())!=FALSE,"Cannot isolate preferences");
        Settings config;
        check(fs::path(config.directory).parent_path()==root,"Profile isolation failed");
        exercise(argv[1],config,argc==3 && !lstrcmpW(argv[2],L"--pointer"),
                 argc==3 && !lstrcmpW(argv[2],L"--switch"));
        testSectionResets(argv[1],config);
        fs::remove(config.file);
        fs::remove(config.directory);
        // The Windows shell can create cache directories when testing a real app launch.
        // Only remove the empty directories it created under our unique test profile.
        for(auto name:{L"Microsoft/Windows/Caches",L"Microsoft/Windows",L"Microsoft"}) {
            auto dir=root/name;
            if(fs::is_directory(dir) && fs::is_empty(dir)) fs::remove(dir);
        }
        if(fs::is_empty(root)) fs::remove(root);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr,"FAIL %s\n",error.what());
        return 1;
    }
}
