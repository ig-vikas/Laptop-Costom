#include "installed_apps.h"
#include "actions.h"
#include <shobjidl.h>
#include <commdlg.h>
#include <wrl/client.h>

namespace lc {
namespace {
using radial::Entry;
using radial::Kind;
using radial::kinds;
using Microsoft::WRL::ComPtr;
constexpr int nameField=481,stepsList=482,addStep=483,editStep=484,removeStep=485,upStep=486,downStep=487;
constexpr int typeBox=491,caption=492,targetBox=493,builtinBox=494,browseButton=495;
constexpr Kind types[]{Kind::Installed,Kind::Website,Kind::Folder,Kind::Program,Kind::Keys,Kind::Builtin};
std::wstring fieldText(HWND dialog,int id) {
    wchar_t value[2049]{};
    GetDlgItemTextW(dialog,id,value,ARRAYSIZE(value));
    return value;
}
void show(HWND dialog,int id,bool visible) {ShowWindow(GetDlgItem(dialog,id),visible?SW_SHOW:SW_HIDE);}
void warning(HWND owner,const std::wstring& message) {MessageBoxW(owner,message.c_str(),L"Laptop Custom",MB_ICONWARNING);}
void selectType(HWND dialog,Kind kind) {
    auto it=std::find(std::begin(types),std::end(types),kind);
    SendDlgItemMessageW(dialog,typeBox,CB_SETCURSEL,it-std::begin(types),0);
}
void refreshTarget(HWND dialog,const Entry& step) {
    const bool builtin=step.kind==Kind::Builtin,app=step.kind==Kind::Installed;
    show(dialog,builtinBox,builtin);show(dialog,targetBox,!builtin);
    show(dialog,browseButton,app || step.kind==Kind::Program || step.kind==Kind::Folder);
    const auto title=app?L"Installed app":builtin?L"Windows action":step.kind==Kind::Keys?
        L"Key combination (for example, Win+V)":step.kind==Kind::Website?L"Website address":L"Path";
    SetDlgItemTextW(dialog,caption,title);
    SendDlgItemMessageW(dialog,targetBox,EM_SETREADONLY,app,0);
    SetDlgItemTextW(dialog,targetBox,(app?step.label:step.target).c_str());
    if(builtin) {
        auto it=std::find_if(std::begin(builtins),std::end(builtins),[&](auto b){return step.target==b.id;});
        SendDlgItemMessageW(dialog,builtinBox,CB_SETCURSEL,it==std::end(builtins)?0:it-std::begin(builtins),0);
    }
}
std::wstring browsePath(HWND owner,bool folder) {
    ComPtr<IFileOpenDialog> dialog;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)))) return {};
    DWORD options{};
    dialog->GetOptions(&options);
    dialog->SetOptions(options|FOS_FORCEFILESYSTEM|FOS_NOCHANGEDIR|(folder?FOS_PICKFOLDERS:FOS_NODEREFERENCELINKS));
    ComPtr<IShellItem> item;
    PWSTR path{};
    if(FAILED(dialog->Show(owner)) || FAILED(dialog->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))) return {};
    std::wstring result(path);CoTaskMemFree(path);return result;
}
INT_PTR CALLBACK stepProc(HWND dialog,UINT msg,WPARAM w,LPARAM l) {
    auto step=reinterpret_cast<Entry*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if(msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dialog,DWLP_USER,l);step=reinterpret_cast<Entry*>(l);
        for(auto kind:types) SendDlgItemMessageW(dialog,typeBox,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(kinds[int(kind)]));
        for(auto b:builtins) SendDlgItemMessageW(dialog,builtinBox,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(b.title));
        SendDlgItemMessageW(dialog,targetBox,EM_SETLIMITTEXT,2048,0);
        selectType(dialog,step->kind);refreshTarget(dialog,*step);return TRUE;
    }
    if(msg==WM_CLOSE) {EndDialog(dialog,IDCANCEL);return TRUE;}
    if(!step || msg!=WM_COMMAND) return FALSE;
    int id=LOWORD(w);
    if(id==IDCANCEL) {EndDialog(dialog,IDCANCEL);return TRUE;}
    if(id==typeBox && HIWORD(w)==CBN_SELCHANGE) {
        auto i=SendDlgItemMessageW(dialog,typeBox,CB_GETCURSEL,0,0);
        if(i>=0 && size_t(i)<std::size(types)) {
            *step=Entry{L"",L"",L"",types[i]};
            refreshTarget(dialog,*step);
        }
        return TRUE;
    }
    if(id==browseButton) {
        if(step->kind==Kind::Installed) {
            auto app=chooseInstalledApp(dialog,true);
            if(app) {*step=std::move(*app);selectType(dialog,step->kind);refreshTarget(dialog,*step);}
        } else {
            auto path=browsePath(dialog,step->kind==Kind::Folder);
            if(!path.empty()) SetDlgItemTextW(dialog,targetBox,path.c_str());
        }
        return TRUE;
    }
    if(id!=IDOK) return FALSE;
    if(step->kind==Kind::Builtin) {
        auto i=SendDlgItemMessageW(dialog,builtinBox,CB_GETCURSEL,0,0);
        if(i<0 || size_t(i)>=std::size(builtins)) return TRUE;
        step->target=builtins[i].id;
    } else if(step->kind!=Kind::Installed) step->target=fieldText(dialog,targetBox);
    if(step->kind==Kind::Installed && step->target.empty()) {warning(dialog,L"Choose an installed app first.");return TRUE;}
    auto issue=validateAction(*step);
    if(!issue.empty()) {warning(dialog,issue);return TRUE;}
    EndDialog(dialog,IDOK);return TRUE;
}
struct ModeEditor {
    Entry& mode;
    std::vector<Entry> steps;
    void buttons(HWND dialog) const {
        int index=int(SendDlgItemMessageW(dialog,stepsList,LB_GETCURSEL,0,0));
        EnableWindow(GetDlgItem(dialog,addStep),steps.size()<12);
        EnableWindow(GetDlgItem(dialog,editStep),index>=0);
        EnableWindow(GetDlgItem(dialog,removeStep),index>=0);
        EnableWindow(GetDlgItem(dialog,upStep),index>0);
        EnableWindow(GetDlgItem(dialog,downStep),index>=0 && size_t(index+1)<steps.size());
        EnableWindow(GetDlgItem(dialog,IDOK),!steps.empty());
    }
    void refresh(HWND dialog,int selected) const {
        auto list=GetDlgItem(dialog,stepsList);
        SendMessageW(list,LB_RESETCONTENT,0,0);
        for(const auto& step:steps) {
            auto name=step.target;
            if(step.kind==Kind::Builtin) for(auto b:builtins) if(name==b.id) {name=b.title;break;}
            if(step.kind==Kind::Installed && !step.label.empty()) name=step.label;
            std::wstring row=std::wstring(kinds[int(step.kind)])+L"   \u00b7   "+name;
            SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(row.c_str()));
        }
        SendMessageW(list,LB_SETCURSEL,selected,0);buttons(dialog);
    }
};
INT_PTR CALLBACK modeProc(HWND dialog,UINT msg,WPARAM w,LPARAM l) {
    auto state=reinterpret_cast<ModeEditor*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if(msg==WM_INITDIALOG) {
        state=reinterpret_cast<ModeEditor*>(l);SetWindowLongPtrW(dialog,DWLP_USER,l);
        SendDlgItemMessageW(dialog,nameField,EM_SETLIMITTEXT,36,0);
        SetDlgItemTextW(dialog,nameField,state->mode.label.c_str());
        state->refresh(dialog,0);return TRUE;
    }
    if(msg==WM_CLOSE) {EndDialog(dialog,IDCANCEL);return TRUE;}
    if(!state || msg!=WM_COMMAND) return FALSE;
    const int id=LOWORD(w);
    auto& steps=state->steps;
    int index=int(SendDlgItemMessageW(dialog,stepsList,LB_GETCURSEL,0,0));
    if(id==IDCANCEL) {EndDialog(dialog,IDCANCEL);return TRUE;}
    if(id==IDOK) {
        auto name=fieldText(dialog,nameField);
        if(name.find_first_not_of(L" \t")==name.npos) {warning(dialog,L"Enter a name for the mode.");return TRUE;}
        auto next=state->mode;
        next.label=name;next.target=sequenceText(steps);next.kind=Kind::Sequence;
        auto issue=validateAction(next);
        if(!issue.empty()) {warning(dialog,issue);return TRUE;}
        if(next.target.size()>16000) {warning(dialog,L"Shorten the step targets to save this mode.");return TRUE;}
        state->mode=std::move(next);EndDialog(dialog,IDOK);return TRUE;
    }
    if(id==stepsList && HIWORD(w)==LBN_SELCHANGE) {state->buttons(dialog);return TRUE;}
    const bool adding=id==addStep;
    if(!adding && (index<0 || size_t(index)>=steps.size())) return FALSE;
    if(adding || id==editStep || (id==stepsList && HIWORD(w)==LBN_DBLCLK)) {
        if(adding && steps.size()>=12) return TRUE;
        Entry step=adding?Entry{L"",L"",L"",Kind::Installed}:steps[index];
        if(DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(490),dialog,stepProc,reinterpret_cast<LPARAM>(&step))==IDOK) {
            if(adding) {index=int(steps.size());steps.push_back(std::move(step));}
            else steps[index]=std::move(step);
        }
    } else if(id==removeStep) {
        steps.erase(steps.begin()+index);index=std::min(index,int(steps.size())-1);
    } else if(id==upStep || id==downStep) {
        int to=index+(id==upStep?-1:1);
        if(to>=0 && size_t(to)<steps.size()) {std::swap(steps[index],steps[to]);index=to;}
    } else return FALSE;
    state->refresh(dialog,index);return TRUE;
}
}
bool editMode(HWND owner,radial::Entry& mode) {
    ModeEditor state{mode,sequenceSteps(mode)};
    if(std::any_of(state.steps.begin(),state.steps.end(),[](auto& step){return step.kind==Kind::Installed;})) {
        std::vector<InstalledApp> apps;listInstalledApps(apps);
        for(auto& step:state.steps) if(step.kind==Kind::Installed) {
            auto app=std::find_if(apps.begin(),apps.end(),[&](auto& value){return value.id==step.target;});
            step.label=app==apps.end()?step.target:app->name;
        }
    }
    return DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(480),owner,modeProc,
        reinterpret_cast<LPARAM>(&state))==IDOK;
}
}
