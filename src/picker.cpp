#include "installed_apps.h"
#include <commdlg.h>

namespace lc {
namespace {
constexpr int dialogId=470,searchId=471,listId=472,statusId=473,fileId=474;
constexpr UINT loadList=WM_APP+61;
struct Picker {
    bool adding;
    std::vector<InstalledApp> apps;
    std::optional<radial::Entry> choice;
    bool loadFailed=false;
    void filter(HWND dialog) {
        wchar_t query[160]{};
        GetDlgItemTextW(dialog,searchId,query,ARRAYSIZE(query));
        HWND list=GetDlgItem(dialog,listId);
        SendMessageW(list,WM_SETREDRAW,FALSE,0);
        SendMessageW(list,LB_RESETCONTENT,0,0);
        for(size_t i=0;i<apps.size();++i) {
            if(*query && FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,
                apps[i].name.c_str(),-1,query,-1,nullptr,nullptr,nullptr,0)<0) continue;
            auto row=SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(apps[i].name.c_str()));
            if(row>=0) SendMessageW(list,LB_SETITEMDATA,row,i);
        }
        const int count=int(SendMessageW(list,LB_GETCOUNT,0,0));
        if(count) SendMessageW(list,LB_SETCURSEL,0,0);
        SendMessageW(list,WM_SETREDRAW,TRUE,0);
        InvalidateRect(list,nullptr,TRUE);
        EnableWindow(GetDlgItem(dialog,IDOK),count>0);
        const auto message=count?std::to_wstring(count)+(count==1?L" app":L" apps"):
            loadFailed?L"Windows could not load the list. Browse for an app.":L"No matching apps. Try another name or browse.";
        SetDlgItemTextW(dialog,statusId,message.c_str());
    }
    void select(std::wstring name,std::wstring target,radial::Kind kind) {
        if(name.size()>36) {name.resize(36);if(IS_HIGH_SURROGATE(name.back())) name.pop_back();}
        choice=radial::Entry{std::move(name),std::move(target),L"",kind};
    }
};
INT_PTR CALLBACK pickerProc(HWND dialog,UINT msg,WPARAM wp,LPARAM lp) {
    auto picker=reinterpret_cast<Picker*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if(msg==WM_INITDIALOG) {
        picker=reinterpret_cast<Picker*>(lp);
        SetWindowLongPtrW(dialog,DWLP_USER,lp);
        SetWindowTextW(dialog,picker->adding?L"Add app":L"Replace app");
        SendDlgItemMessageW(dialog,searchId,EM_SETLIMITTEXT,159,0);
        EnableWindow(GetDlgItem(dialog,IDOK),FALSE);
        PostMessageW(dialog,loadList,0,0);return TRUE;
    }
    if(!picker) return FALSE;
    if(msg==loadList) {
        picker->loadFailed=FAILED(listInstalledApps(picker->apps));
        picker->filter(dialog);return TRUE;
    }
    if(msg==WM_CLOSE) {EndDialog(dialog,IDCANCEL);return TRUE;}
    if(msg!=WM_COMMAND) return FALSE;
    const int id=LOWORD(wp),event=HIWORD(wp);
    if(id==searchId && event==EN_CHANGE) {picker->filter(dialog);return TRUE;}
    if(id==IDCANCEL) {EndDialog(dialog,IDCANCEL);return TRUE;}
    if(id==IDOK || (id==listId && event==LBN_DBLCLK)) {
        auto row=SendDlgItemMessageW(dialog,listId,LB_GETCURSEL,0,0);
        if(row==LB_ERR) return TRUE;
        auto index=SendDlgItemMessageW(dialog,listId,LB_GETITEMDATA,row,0);
        if(index<0 || size_t(index)>=picker->apps.size()) return TRUE;
        const auto& app=picker->apps[index];
        picker->select(app.name,app.id,radial::Kind::Installed);
        EndDialog(dialog,IDOK);return TRUE;
    }
    if(id==fileId) {
        wchar_t path[4096]{};
        OPENFILENAMEW file{sizeof(file)};
        file.hwndOwner=dialog;file.lpstrFile=path;file.nMaxFile=ARRAYSIZE(path);
        file.lpstrFilter=L"Apps and shortcuts\0*.exe;*.lnk\0";
        file.Flags=OFN_NODEREFERENCELINKS|OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
        if(GetOpenFileNameW(&file)) {
            std::wstring name=path+file.nFileOffset;
            if(auto dot=name.rfind(L'.');dot!=name.npos) name.resize(dot);
            picker->select(name,path,radial::Kind::Program);
            EndDialog(dialog,IDOK);
        }
        return TRUE;
    }
    return FALSE;
}
}
std::optional<radial::Entry> chooseInstalledApp(HWND owner,bool adding) {
    Picker picker{adding,{},{}};
    auto status=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(dialogId),owner,pickerProc,
                                reinterpret_cast<LPARAM>(&picker));
    if(status==-1) MessageBoxW(owner,L"Windows could not display the app picker.",L"Laptop Custom",MB_ICONWARNING);
    return std::move(picker.choice);
}
}
