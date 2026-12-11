#include "app.h"
#include "actions.h"
#include "installed_apps.h"
#include "fan.h"
#include "launcher.h"
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <map>
#include <memory>
#include <new>
#include <shobjidl.h>

namespace lc {
namespace {
using namespace radial;
using std::wstring;
constexpr int width=990,height=642;
constexpr DWORD style=WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
constexpr int nav=200, saveId=210, undoId=211, groupId=220, itemId=230,
    kindId=240,targetId=241,browseId=242,hintId=243,addAppId=244,replaceAppId=245,newModeId=246,editModeId=247, themeId=250, markId=260,
    imageId=261,resetThemeId=262, colorId=270,numberId=300,flagId=330,
    importId=350,exportId=351,resetId=352, rowId=360;
constexpr const wchar_t* tabs[]{L"Menu editor",L"Themes",L"Layout",L"Behavior",L"Preferences"};
constexpr int resetTabBase=370;
constexpr const wchar_t* resetLabels[]{L"Reset menu",L"Reset both themes",L"Reset layout",L"Reset behavior",L"Reset preferences"};
// These bounds also partition the controls copied by a section reset.
constexpr int timingStart=10,layoutFlagsStart=4,preferencesFlagsStart=6;
constexpr const wchar_t* marks[]{L"Supplied image",L"Straw hat",L"My image",L"Faceted star"};
constexpr const wchar_t* themes[]{L"Black Panther",L"Luffy  /  Straw Hat"};
constexpr const wchar_t* symbols[]{L"\ue80a",L"\ue838",L"\ue7f4",L"\ue9e9",L"\ue945",L"\ue80f",
    L"\ue710",L"\ue8a5",L"\ue774",L"\ue72e",L"\ue753",L"\ue713",L"\ue81c",L"\ue823",L"\ue768",L"\ue7f8"};
constexpr const wchar_t* iconNames[]{L"Grid",L"Folder",L"Display",L"Sliders",L"Lightning",L"Home",
    L"Add",L"Favorite",L"Globe",L"Lock",L"Flash",L"Settings",L"Car",L"Recent",L"Play",L"Power"};
COLORREF rgb(unsigned c) {return RGB(c>>16,(c>>8)&255,c&255);}
unsigned hex(COLORREF c) {return (GetRValue(c)<<16)|(GetGValue(c)<<8)|GetBValue(c);}
struct Label {wstring text; int x,y,w,h; float size; unsigned color; bool bold;};
struct Button {bool selected=false; unsigned color=0; bool symbol=false; bool dropdown=false;};
wstring readText(HWND w) {
    wstring text(GetWindowTextLengthW(w)+1,L'\0');
    text.resize(GetWindowTextW(w,text.data(),static_cast<int>(text.size())));
    return text;
}
wstring browse(HWND window,const wchar_t* filter,bool save=false) {
    wchar_t file[4096]{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize=sizeof(dialog); dialog.hwndOwner=window;
    dialog.lpstrFilter=filter; dialog.lpstrFile=file; dialog.nMaxFile=ARRAYSIZE(file);
    dialog.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_EXPLORER|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if (save) dialog.lpstrDefExt=L"json";
    if (save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog)) return file;
    return {};
}
struct View : Graphics {
    App& app;
    HWND hwnd;
    Profile draft;
    int tab=0,group=0,item=0;
    float scale=1;
    HFONT font{};
    HBRUSH fieldBrush{};
    std::vector<Label> labels;
    std::map<int,Button> buttons;
    std::vector<HWND> children;
    bool dirty=false,building=false;
    Hit drag;
    Point startDrag{};
    std::unique_ptr<Painter> preview;
    Surface surface;
    wstring notice;
    View(App& a, HWND w) : app(a),hwnd(w),draft(a.settings.profile) {}
    ~View() {
        if (font) DeleteObject(font);
        if (fieldBrush) DeleteObject(fieldBrush);
    }
    const Palette& palette() const {return draft.colors();}
    unsigned muted() const {return mix(palette().panel,palette().text,72);}
    int px(int value) const {return static_cast<int>(std::round(value*scale));}
    HWND widget(int id) const {return GetDlgItem(hwnd,id);}
    Category& category() {return draft.menu[group];}
    Entry& command() {return category().items[item];}
    void error(const wstring& text) {MessageBoxW(hwnd,text.c_str(),title,MB_ICONWARNING);}
    void changed() {
        if (tab==2) preview.reset();
        dirty=true;
        notice.clear();
        InvalidateRect(hwnd,nullptr,FALSE);
        if (widget(saveId)) InvalidateRect(widget(saveId),nullptr,FALSE);
    }
    void label(wstring name,int x,int y,int w,int h=20,float size=13,unsigned color=0,bool bold=false) {
        labels.push_back({std::move(name),x,y,w,h,size,color?color:muted(),bold});
    }
    HWND child(int id,const wchar_t* cls,const wstring& value,DWORD controlStyle,int x,int y,int w,int h) {
        HWND c=CreateWindowExW(0,cls,value.c_str(),WS_VISIBLE|WS_CHILD|WS_TABSTOP|controlStyle,
                 px(x),px(y),px(w),px(h),hwnd,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                 GetModuleHandleW(nullptr),nullptr);
        if (c) {
            children.push_back(c);
            SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
        }
        return c;
    }
    void button(int id,const wstring& text,int x,int y,int w,int h=35,bool selected=false,
                unsigned color=0,bool glyph=false,bool dropdown=false) {
        buttons[id]={selected,color,glyph,dropdown};
        HWND c=child(id,L"BUTTON",text,BS_OWNERDRAW,x,y,w,h);
        SetWindowSubclass(c,buttonProc,1,reinterpret_cast<DWORD_PTR>(this));
    }
    void edit(int id,const wstring& text,int x,int y,int w,int limit,bool multiline=false) {
        wstring source=text;
        if (multiline) {
            source.erase(std::remove(source.begin(),source.end(),L'\r'),source.end());
            for(size_t i=0;(i=source.find(L'\n',i))!=source.npos;i+=2) source.insert(i,1,L'\r');
        }
        auto bits=multiline ? ES_MULTILINE|ES_WANTRETURN|ES_AUTOVSCROLL|WS_VSCROLL : ES_AUTOHSCROLL;
        HWND field=child(id,L"EDIT",source,bits|(id>=numberId && id<flagId?ES_NUMBER:0),x,y+6,w,multiline?63:24);
        SendMessageW(field,EM_SETLIMITTEXT,limit,0);
        SendMessageW(field,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(px(8),px(8)));
    }
    void menuRow(int id,const wchar_t* caption,int y,const wstring& text,const wstring& icon,unsigned accent) {
        label(caption,40,y,190);
        button(id,text,40,y+23,230,36,false,0,false,true);
        const wchar_t* ops[]={L"+",L"\u2212",L"\u2191",L"\u2193"};
        for(int i=0;i<4;++i) button(id+1+i,ops[i],275+i*46,y+23,43);
        label(L"Name",40,y+66,180);
        label(L"Icon",322,y+66,50);
        label(L"Color",392,y+66,60);
        edit(id+5,text,40,y+88,268,id==groupId?24:36);
        button(id+6,icon.empty()?L"\ue710":icon,320,y+88,60,35,false,0,true);
        button(id+7,L"",390,y+88,66,35,false,accent?accent:palette().light);
    }
    void menuPage() {
        menuRow(groupId,L"Category",138,category().label,category().symbol,category().accent);
        menuRow(itemId,L"Command",276,command().label,command().symbol,command().accent);
        const bool modeGroup=category().label==L"Modes" ||
            std::any_of(category().items.begin(),category().items.end(),[](auto& cmd){return cmd.kind==Kind::Sequence;});
        button(modeGroup?newModeId:addAppId,modeGroup?L"New mode":L"Add app",233,269,104,27);
        button(modeGroup?editModeId:replaceAppId,modeGroup?L"Edit mode":L"Replace app",342,269,114,27);
        label(L"Action",40,411,180);
        label(L"Shortcut hint",273,411,180);
        button(kindId,kinds[static_cast<int>(command().kind)],40,434,221,35,false,0,false,true);
        edit(hintId,command().hint,273,434,183,36);
        const auto k=command().kind;
        bool list=k==Kind::Sequence;
        label(list?L"One action per line":k==Kind::Keys?L"Keys to send":L"Target",40,476,260);
        if (k==Kind::Installed) {
            button(browseId,L"Choose installed app...",40,500,416,36,false,0,false,true);
        } else if (k==Kind::Builtin) {
            wstring text=command().target;
            for (auto& e:builtins) if(e.id==text) {text=e.title;break;}
            button(browseId,text,40,500,416,36,false,0,false,true);
        } else {
            bool pick=k==Kind::Program || k==Kind::Folder || list;
            edit(targetId,command().target,40,500,pick?320:416,list?16000:2048,list);
            if (pick) button(browseId,list?L"Edit steps":L"Browse",367,500,89);
            if (k==Kind::Keys) label(L"Examples    Win+V     Ctrl+Shift+Esc     F5",40,540,410);
        }
    }
    void themesPage() {
        label(L"Theme",40,142,400);
        for(int i=0;i<2;++i) button(themeId+i,themes[i],40+211*i,170,205,42,i==draft.theme);
        label(L"Center icon",40,229,300);
        button(markId,marks[palette().mark],40,255,236,36,false,0,false,true);
        button(imageId,L"Import image",283,255,173);
        label(L"Colors",40,308,380);
        for(int i=0;i<8;++i) button(colorId+i,swatches[i].title,40+211*(i%2),334+(i/2)*43,
                                         205,36,false,palette().*swatches[i].field);
        button(resetThemeId,L"Restore theme",40,520,168);
        label(L"Changes apply to this theme.",221,521,236,34);
    }
    void optionsPage() {
        const int start=tab==2 ? 0:timingStart,end=tab==2?timingStart:int(std::size(ranges));
        for (int i=start;i<end;++i) {
            const auto& range=ranges[i];
            const int x=40+214*((i-start)%2),y=143+65*((i-start)/2);
            label(range.title,x,y,200);
            edit(numberId+i,std::to_wstring(draft.*range.field),x,y+21,80,4);
            label(std::to_wstring(range.low)+L" \u2013 "+std::to_wstring(range.high),x+90,y+24,110,30,12);
        }
        if (tab==2) {
            toggle(4,40,484,201);
            toggle(5,254,484,201);
            label(L"Drag a wedge in the preview to change its order.",40,537,415);
        } else {
            for(int i=0;i<layoutFlagsStart;++i) toggle(i,40+(i%2)*214,361+(i/2)*50,201);
            label(L"Windows reduced motion also applies to the launcher.",40,473,416);
            label(L"Right-click the desktop icon to return to settings.",40,504,416);
        }
    }
    void toggle(int i,int x,int y,int w) {
        button(flagId+i,flags[i].label,x,y,w,40,draft.*flags[i].field);
    }
    void preferences() {
        label(L"Commands",40,142,404);
        toggle(6,40,167,416);
        label(L"Preview shows the selected command without running it.",40,213,420,23,13);
        label(L"Sign-in",40,253,405);
        toggle(7,40,278,416);
        label(L"Off + close fully exits Laptop Custom.",40,325,410);
        label(L"Profiles",40,371,400);
        button(importId,L"Import JSON",40,400,201);
        button(exportId,L"Export JSON",254,400,202);
        label(L"Review imported commands before applying them.",40,446,415);
        button(resetId,L"Restore all defaults",40,500,218);
    }
    void build(int focus=0) {
        building=true;
        for (auto child:children) DestroyWindow(child);
        buttons.clear();children.clear();labels.clear();
        if (fieldBrush) DeleteObject(fieldBrush);
        if (font) DeleteObject(font);
        fieldBrush=CreateSolidBrush(rgb(mix(palette().panel,palette().text,7)));
        font=CreateFontW(-px(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,
                         CLEARTYPE_QUALITY,0,L"Segoe UI");
        group=std::clamp(group,0,draft.count()-1);
        item=std::clamp(item,0,category().count()-1);
        label(L"Radial menu",24,12,350,44,29,palette().text,true);
        button(toggleId,L"Enable radial menu",736,16,230,40);
        for(int i=0;i<5;++i) button(nav+i,tabs[i],24+141*i,68,134,36,tab==i);
        button(resetTabBase+tab,resetLabels[tab],756,68,210,36);
        label(L"Live preview",530,142,220,30,18,palette().text,true);
        label(L"Drag to reorder",814,144,140,24,13);
        label(L"Desktop only    /    Bottom left",530,541,405,22);
        if (tab==0) menuPage();
        if (tab==1) themesPage();
        if (tab==2 || tab==3) optionsPage();
        if (tab==4) preferences();
        button(undoId,L"Revert",592,590,101);
        button(saveId,L"Apply",701,590,103,38,true);
        button(closeId,app.launcher?L"Close settings":L"Exit app",812,590,154,38);
        building=false;
        RedrawWindow(hwnd,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        if (focus && widget(focus)) SetFocus(widget(focus));
    }
    void shape(float x,float y,float w,float h,float r,unsigned c) {
        if(draft.theme==1 && w>60 && h>=22) {
            paper({x+.8f,y+.8f,x+w-.8f,y+h-.8f},c,palette().edge,.8f);
            return;
        }
        brush->SetColor(D2D1::ColorF(c));
        rt->FillRoundedRectangle(D2D1::RoundedRect({x,y,x+w,y+h},r,r),brush);
    }
    void text(const wstring& s,float x,float y,float w,float h,float size,unsigned color,bool bold=false,
              bool center=false,bool symbol=false) {
        IDWriteTextFormat* face{};
        if (FAILED(fonts->CreateTextFormat(symbol?L"Segoe MDL2 Assets":draft.theme && bold?L"Segoe Print":L"Segoe UI",nullptr,
            bold?DWRITE_FONT_WEIGHT_SEMI_BOLD:DWRITE_FONT_WEIGHT_NORMAL,DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,size,L"en-US",&face))) return;
        face->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        face->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        if(center) face->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        brush->SetColor(D2D1::ColorF(color));
        rt->DrawText(s.c_str(),static_cast<UINT32>(s.size()),face,{x,y,x+w,y+h},brush,D2D1_DRAW_TEXT_OPTIONS_CLIP);
        face->Release();
    }
    bool begin(HDC dc,HWND w) {
        RECT area{};
        GetClientRect(w,&area);
        if (IsRectEmpty(&area) || !target() || FAILED(rt->BindDC(dc,&area))) return false;
        rt->BeginDraw();
        rt->SetTransform(D2D1::Matrix3x2F::Scale(scale,scale));
        return true;
    }
    void end() {
        if (FAILED(rt->EndDraw())) {release(rt);release(brush);InvalidateRect(hwnd,nullptr,FALSE);}
    }
    void drawButton(const DRAWITEMSTRUCT& d) {
        auto i=buttons.find(d.CtlID);
        if (i==buttons.end() || !begin(d.hDC,d.hwndItem)) return;
        const auto& b=i->second;
        const auto& p=palette();
        float w=d.rcItem.right/scale,h=d.rcItem.bottom/scale;
        bool toggle=d.CtlID==toggleId;
        bool setting=d.CtlID>=flagId && d.CtlID<flagId+8;
        bool active=toggle ? app.launcher!=nullptr : b.selected;
        bool outside=toggle || (d.CtlID>=nav && d.CtlID<=undoId) || d.CtlID==closeId ||
                     (d.CtlID>=resetTabBase && d.CtlID<resetTabBase+std::size(tabs));
        unsigned background=outside?p.background:p.panel;
        bool solid=active && !toggle && !setting;
        unsigned fill=solid?p.light:active?mix(p.panel,p.accent,28):mix(background,p.text,8);
        rt->Clear(D2D1::ColorF(background));
        if (d.itemState&ODS_SELECTED) fill=mix(fill,p.light,22);
        shape(0,0,w,h,9,(d.itemState&ODS_FOCUS)?p.light:active?p.light:mix(background,p.text,15));
        shape(1,1,w-2,h-2,8,fill);
        unsigned fg=solid && !draft.theme?p.background:p.text;
        float left=5,right=5;
        if (b.color || (d.CtlID>=colorId && d.CtlID<colorId+8)) {
            shape(10,(h-18)/2,19,18,6,b.color);
            left=36;
            if (d.CtlID==groupId+7 || d.CtlID==itemId+7) shape(9,7,w-18,h-14,6,b.color);
        }
        if (toggle || setting) {
            right=51;
            shape(w-48,h/2-10,38,20,10,active?p.light:mix(p.panel,p.text,31));
            shape(w-(active?27:45),h/2-7,14,14,7,active?p.background:p.text);
        }
        if (b.dropdown) {
            right=26;
            text(L"\ue70d",w-26,0,22,h,11,fg,false,true,true);
        }
        const bool centered=!b.dropdown && !toggle && !setting && !b.color;
        if (!centered && !b.color) left=11;
        text(readText(d.hwndItem),left,0,w-left-right,h,b.symbol?18.f:14.f,fg,
             active && !b.symbol,centered,b.symbol);
        end();
    }
    bool invalidPreview() const {return std::any_of(std::begin(ranges),std::end(ranges),[&](auto r){return draft.*r.field<r.low || draft.*r.field>r.high;});}
    float previewScale() const {return scale*.735f*std::min(1.02f,draft.size/100.f);}
    POINT previewAnchor() const {return {px(551),px(510)};}
    void draw(HDC dc) {
        if (!begin(dc,hwnd)) return;
        const auto& p=palette();
        rt->Clear(D2D1::ColorF(p.background));
        shape(22,122,454,455,16,p.panel);
        shape(492,122,474,455,16,mix(p.background,p.panel,36));
        for (auto& l:labels) text(l.text,float(l.x),float(l.y),float(l.w),float(l.h),l.size,l.color,l.bold);
        const auto status=!notice.empty()?notice:dirty?L"Unsaved changes":app.launcher?
            L"Enabled   \u00b7   Win + D to show the desktop. Hover over the icon.":L"Off   \u00b7   Closing settings exits Laptop Custom.";
        text(status,24,588,555,44,14,dirty && !draft.theme?p.light:muted());
        end();
        const float factor=previewScale();
        if (invalidPreview()) return;
        if (!surface.resize(factor,outer+5,outer+5)) return;
        if (!preview) {
            preview=std::make_unique<Painter>(draft);
            if (!preview->init()) {preview.reset();return;}
        }
        if (!preview->draw(surface,factor,{group,item,1,1})) return;
        auto center=previewAnchor();
        AlphaBlend(dc,center.x-surface.origin.x,center.y-surface.origin.y,surface.size.cx,surface.size.cy,
                   surface.dc,0,0,surface.size.cx,surface.size.cy,{AC_SRC_OVER,0,255,AC_SRC_ALPHA});
    }
    static LRESULT CALLBACK buttonProc(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR ref) {
        auto* view=reinterpret_cast<View*>(ref);
        if (msg==BM_GETCHECK && GetDlgCtrlID(w)==toggleId) return view->app.launcher?BST_CHECKED:BST_UNCHECKED;
        if (msg==WM_SETCURSOR) {SetCursor(LoadCursorW(nullptr,IDC_HAND));return TRUE;}
        if (msg==WM_NCDESTROY) RemoveWindowSubclass(w,buttonProc,1);
        return DefSubclassProc(w,msg,wp,lp);
    }
    #include "editor.inc"

};

constexpr UINT editButton=WM_APP+40;
float editorScale(HWND window,UINT dpi) {
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTOPRIMARY),&monitor);
    RECT r=monitor.rcWork;
    return std::min({dpi/96.f,(r.right-r.left-24)/float(width),(r.bottom-r.top-64)/float(height)});
}
LRESULT CALLBACK editorProc(HWND window,UINT msg,WPARAM w,LPARAM l) {
    auto v=reinterpret_cast<View*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if(msg==WM_CREATE) {
        auto app=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        v=new(std::nothrow) View(*app,window);
        if(!v) return -1;
        SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(v));
        if(!v->initializeGraphics()) return -1;
        BOOL dark=TRUE;DwmSetWindowAttribute(window,20,&dark,sizeof(dark));
        v->scale=editorScale(window,GetDpiForWindow(window));v->build();return 0;
    }
    if(!v) return DefWindowProcW(window,msg,w,l);
    switch(msg) {
    case WM_DRAWITEM: v->drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(l));return TRUE;
    case WM_PRINTCLIENT: v->draw(reinterpret_cast<HDC>(w));return 0;
    case WM_PAINT: {PAINTSTRUCT paint{};auto dc=BeginPaint(window,&paint);v->draw(dc);EndPaint(window,&paint);return 0;}
    case WM_CTLCOLOREDIT: {
        auto dc=reinterpret_cast<HDC>(w);
        SetBkColor(dc,rgb(mix(v->palette().panel,v->palette().text,7)));
        SetTextColor(dc,rgb(v->palette().text));return reinterpret_cast<LRESULT>(v->fieldBrush);
    }
    case WM_ERASEBKGND:return TRUE;
    case WM_COMMAND:
        if(HIWORD(w)==EN_CHANGE) v->edited(LOWORD(w));
        else if(HIWORD(w)==BN_CLICKED && !v->building) {
            if(LOWORD(w)==toggleId) v->clicked(toggleId);
            else PostMessageW(window,editButton,LOWORD(w),0);
        }
        return 0;
    case editButton:v->clicked(int(w));return 0;
    case WM_LBUTTONDOWN:v->drag=v->previewHit(l);if(v->drag.zone!=Zone::outside) SetCapture(window);return 0;
    case WM_LBUTTONUP:if(GetCapture()==window) {auto from=v->drag;ReleaseCapture();v->select(from,v->previewHit(l));}return 0;
    case refreshEditor:v->build();return 0;
    case WM_DPICHANGED: {
        auto r=*reinterpret_cast<RECT*>(l);
        v->scale=editorScale(window,HIWORD(w));RECT area{0,0,v->px(width),v->px(height)};
        AdjustWindowRectExForDpi(&area,style,FALSE,0,HIWORD(w));
        SetWindowPos(window,nullptr,r.left,r.top,area.right-area.left,area.bottom-area.top,SWP_NOZORDER|SWP_NOACTIVATE);
        v->build();return 0;
    }
    case WM_CLOSE:
        if(v->dirty) {
            auto answer=MessageBoxW(window,L"Apply your changes before closing settings?",title,MB_YESNOCANCEL|MB_ICONQUESTION);
            if(answer==IDCANCEL || (answer==IDYES && !v->save())) return 0;
        }
        v->app.closeEditor();return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(window,GWLP_USERDATA,0);delete v;break;
    }
    return DefWindowProcW(window,msg,w,l);
}
}
HWND createEditor(App& app) {
    WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hIcon=appIcon(32);wc.lpszClassName=windowClass;wc.lpfnWndProc=editorProc;
    RegisterClassW(&wc);
    auto dpi=GetDpiForSystem();float scale=editorScale(nullptr,dpi);
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    RECT r{0,0,LONG(width*scale+.5f),LONG(height*scale+.5f)};
    AdjustWindowRectExForDpi(&r,style,FALSE,0,dpi);
    int w=r.right-r.left,h=r.bottom-r.top;
    return CreateWindowExW(0,windowClass,title,style,(work.right+work.left-w)/2,(work.bottom+work.top-h)/2,w,h,nullptr,nullptr,wc.hInstance,&app);
}
}
