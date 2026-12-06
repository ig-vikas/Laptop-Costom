#include "installed_apps.h"
#include <shlobj.h>
#include <shellapi.h>
#include <wrl/client.h>

namespace lc {
using Microsoft::WRL::ComPtr;
namespace {
std::wstring shellName(IShellItem* item,SIGDN form) {
    PWSTR value{};
    if(FAILED(item->GetDisplayName(form,&value))) return {};
    std::wstring result(value);
    CoTaskMemFree(value);
    return result;
}
// Only entries from Windows' Apps folder are eligible. Items can represent
// desktop shortcuts as well as packaged apps with no executable path.
template<class Visitor> HRESULT visitApps(Visitor visit) {
    ComPtr<IShellItem> folder;
    HRESULT hr=SHGetKnownFolderItem(FOLDERID_AppsFolder,KF_FLAG_DEFAULT,nullptr,IID_PPV_ARGS(&folder));
    if(FAILED(hr)) return hr;
    ComPtr<IEnumShellItems> entries;
    hr=folder->BindToHandler(nullptr,BHID_EnumItems,IID_PPV_ARGS(&entries));
    if(FAILED(hr)) return hr;
    for(;;) {
        ComPtr<IShellItem> item;
        hr=entries->Next(1,item.GetAddressOf(),nullptr);
        if(hr!=S_OK) return hr;
        auto id=shellName(item.Get(),SIGDN_PARENTRELATIVEPARSING);
        if(!id.empty() && visit(item.Get(),id)) return S_OK;
    }
}
}
HRESULT listInstalledApps(std::vector<InstalledApp>& apps) {
    apps.clear();
    auto result=visitApps([&](IShellItem* item,const std::wstring& id){
        auto name=shellName(item,SIGDN_NORMALDISPLAY);
        if(!name.empty() && id.size()<=2048) apps.push_back({std::move(name),id});
        return false;
    });
    std::sort(apps.begin(),apps.end(),[](auto& a,auto& b){
        int order=CompareStringOrdinal(a.name.c_str(),-1,b.name.c_str(),-1,TRUE);
        return order==CSTR_EQUAL?a.id<b.id:order==CSTR_LESS_THAN;
    });
    return FAILED(result)?result:S_OK;
}
std::wstring openInstalledApp(const std::wstring& id) {
    ComPtr<IShellItem> selected;
    const auto status=visitApps([&](IShellItem* item,const std::wstring& key){
        if(key!=id) return false;
        selected=item;return true;
    });
    if(FAILED(status)) return L"Windows could not load the installed apps list.";
    if(!selected) return L"This app is no longer listed by Windows. Choose Replace app in Menu editor.";
    PIDLIST_ABSOLUTE pidl{};
    if(FAILED(SHGetIDListFromObject(selected.Get(),&pidl))) return L"Windows could not locate this app.";
    SHELLEXECUTEINFOW launch{sizeof(launch)};
    launch.fMask=SEE_MASK_INVOKEIDLIST|SEE_MASK_FLAG_NO_UI;
    launch.lpIDList=pidl;launch.nShow=SW_SHOWNORMAL;
    const bool launched=ShellExecuteExW(&launch)!=FALSE;
    CoTaskMemFree(pidl);
    return launched?L"":L"Windows could not open the selected app.";
}
}
