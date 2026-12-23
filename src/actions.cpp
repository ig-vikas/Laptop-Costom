#include "actions.h"
#include "installed_apps.h"
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <cwctype>

namespace lc {
namespace {
using namespace radial;
using std::wstring;
wstring trim(const wstring& s) {
    auto start=s.find_first_not_of(L" \t\r\n");
    return start==s.npos ? L"" : s.substr(start,s.find_last_not_of(L" \t\r\n")-start+1);
}
wstring expand(const wstring& value) {
    DWORD length=ExpandEnvironmentStringsW(value.c_str(),nullptr,0);
    if (!length || length>32768) return {};
    wstring result(length,L'\0');
    if (ExpandEnvironmentStringsW(value.c_str(),result.data(),length)!=length) return {};
    result.pop_back();
    return result;
}
bool present(const wstring& value) {
    return GetFileAttributesW(value.c_str())!=INVALID_FILE_ATTRIBUTES;
}
wstring known(REFKNOWNFOLDERID id) {
    PWSTR result{};
    if (FAILED(SHGetKnownFolderPath(id,KF_FLAG_DONT_VERIFY,nullptr,&result))) return {};
    wstring value=result;
    CoTaskMemFree(result);
    return value;
}
wstring systemFile(const wchar_t* name) {
    wchar_t path[MAX_PATH]{};
    GetSystemDirectoryW(path,MAX_PATH);
    return wstring(path)+L"\\"+name;
}
wstring resolve(const wstring& id) {
    if (id==L"browser") {
        wchar_t path[4096]{};
        DWORD size=ARRAYSIZE(path);
        if (SUCCEEDED(AssocQueryStringW(ASSOCF_IS_PROTOCOL,ASSOCSTR_EXECUTABLE,L"https",L"open",path,&size)))
            return path;
        return L"https://www.google.com/";
    }
    if (id==L"code") {
        for (const auto& path : {known(FOLDERID_LocalAppData)+L"\\Programs\\Microsoft VS Code\\Code.exe",
                                known(FOLDERID_ProgramFiles)+L"\\Microsoft VS Code\\Code.exe"})
            if (present(path)) return path;
        return {};
    }
    if (id==L"terminal") {
        auto wt=known(FOLDERID_LocalAppData)+L"\\Microsoft\\WindowsApps\\wt.exe";
        return present(wt)?wt:systemFile(L"WindowsPowerShell\\v1.0\\powershell.exe");
    }
    if (id==L"calculator") return systemFile(L"calc.exe");
    if (id==L"taskmanager") return systemFile(L"Taskmgr.exe");
    if (id==L"notepad") return systemFile(L"notepad.exe");
    if (id==L"downloads") return known(FOLDERID_Downloads);
    if (id==L"documents") return known(FOLDERID_Documents);
    if (id==L"projects") {
        const auto root=known(FOLDERID_Profile);
        if (!root.empty()) {
            const auto projects=root+L"\\Projects";
            const DWORD attributes=GetFileAttributesW(projects.c_str());
            if (attributes!=INVALID_FILE_ATTRIBUTES && (attributes&FILE_ATTRIBUTE_DIRECTORY))
                return projects;
        }
        return known(FOLDERID_Documents);
    }
    if (id==L"screenshots") {
        auto path=known(FOLDERID_Screenshots);
        return present(path)?path:known(FOLDERID_Pictures);
    }
    if (id==L"recordings") {
        auto parent=known(FOLDERID_Videos);
        auto path=parent+L"\\Screen Recordings";
        return present(path)?path:parent;
    }
    const struct {const wchar_t *name,*uri;} uris[]{
        {L"bluetooth",L"ms-settings:bluetooth"},{L"wifi",L"ms-settings:network-wifi"},
        {L"display",L"ms-settings:display"},{L"volume",L"ms-settings:apps-volume"},
        {L"sound",L"ms-settings:sound"},{L"gaming",L"ms-settings:gaming-gamemode"},
        {L"gamebar",L"ms-settings:gaming-gamebar"},{L"clock",L"ms-clock:"},
        {L"calendar",L"outlookcal:"},{L"settings",L"ms-settings:"}
    };
    for (auto& row : uris) if (id==row.name) return row.uri;
    return {};
}
std::vector<WORD> keyCodes(wstring value) {
    std::vector<WORD> keys;
    for (auto& c:value) c=static_cast<wchar_t>(towupper(c));
    for (;;) {
        auto separator=value.find(L'+');
        auto token=trim(value.substr(0,separator));
        WORD key=0;
        if (separator!=value.npos) {
            if (token==L"WIN") key=VK_LWIN;
            if (token==L"CTRL") key=VK_CONTROL;
            if (token==L"SHIFT") key=VK_SHIFT;
            if (token==L"ALT") key=VK_MENU;
        } else {
            if (token.size()==1 && ((token[0]>=L'A'&&token[0]<=L'Z')||(token[0]>=L'0'&&token[0]<=L'9'))) key=token[0];
            for (int i=1;i<=24;++i) if (token==L"F"+std::to_wstring(i)) key=static_cast<WORD>(VK_F1+i-1);
            const struct {const wchar_t* name; WORD code;} special[]={
                {L"TAB",VK_TAB},{L"ESC",VK_ESCAPE},{L"SPACE",VK_SPACE},{L"ENTER",VK_RETURN},
                {L"LEFT",VK_LEFT},{L"RIGHT",VK_RIGHT},{L"UP",VK_UP},{L"DOWN",VK_DOWN},
                {L"HOME",VK_HOME},{L"END",VK_END},{L"DELETE",VK_DELETE},{L"MUTE",VK_VOLUME_MUTE},
                {L"VOLUMEUP",VK_VOLUME_UP},{L"VOLUMEDOWN",VK_VOLUME_DOWN}
            };
            for (auto& entry:special) if (token==entry.name) key=entry.code;
        }
        if (!key || std::find(keys.begin(),keys.end(),key)!=keys.end()) return {};
        keys.push_back(key);
        if (separator==value.npos) return keys;
        value.erase(0,separator+1);
    }
}
constexpr std::pair<const wchar_t*,Kind> stepPrefixes[]={{L"keys:",Kind::Keys},{L"file:",Kind::Program},
    {L"folder:",Kind::Folder},{L"web:",Kind::Website},{L"app:",Kind::Installed}};
}
std::vector<radial::Entry> sequenceSteps(const radial::Entry& entry) {
    if (entry.kind!=Kind::Sequence) return {entry};
    std::vector<Entry> output;
    size_t start=0;
    while (start<entry.target.size()) {
        auto end=entry.target.find(L'\n',start);
        auto line=trim(entry.target.substr(start,end-start));
        if (!line.empty()) {
            Kind kind=Kind::Builtin;
            for (const auto& prefix : stepPrefixes) {
                if (line.rfind(prefix.first,0)==0) {
                    kind=prefix.second;
                    line=trim(line.substr(lstrlenW(prefix.first)));
                    break;
                }
            }
            output.push_back({entry.label,line,L"",kind});
        }
        if (end==entry.target.npos) break;
        start=end+1;
    }
    return output;
}
std::wstring sequenceText(const std::vector<radial::Entry>& entries) {
    std::wstring text;
    for(const auto& entry:entries) {
        if(!text.empty()) text+=L'\n';
        for(auto prefix:stepPrefixes) if(prefix.second==entry.kind) {text+=prefix.first;break;}
        text+=entry.target;
    }
    return text;
}
namespace {
wstring sendKeys(const wstring& target) {
    const auto keys=keyCodes(target);
    for (int key : {VK_LWIN,VK_RWIN,VK_MENU,VK_CONTROL,VK_SHIFT})
        if (GetAsyncKeyState(key)&0x8000) return L"Release the modifier keys and try again.";
    std::vector<INPUT> input;
    auto add=[&](WORD key,DWORD flags) {
        INPUT i{};
        i.type=INPUT_KEYBOARD;
        i.ki.wVk=key;
        i.ki.dwFlags=flags;
        if (key==VK_LWIN || (key>=VK_PRIOR && key<=VK_DOWN) || key==VK_DELETE) i.ki.dwFlags|=KEYEVENTF_EXTENDEDKEY;
        input.push_back(i);
    };
    for (WORD key:keys) add(key,0);
    for (auto i=keys.rbegin();i!=keys.rend();++i) add(*i,KEYEVENTF_KEYUP);
    UINT count=static_cast<UINT>(input.size());
    auto sent=SendInput(count,input.data(),sizeof(INPUT));
    if (sent==count) return {};
    if (sent) SendInput(count/2,input.data()+count/2,sizeof(INPUT));
    return L"Windows could not send this key combination.";
}
}
std::wstring validateAction(const radial::Entry& entry) {
    auto items=sequenceSteps(entry);
    if (items.empty() || items.size()>12) return L"Use 1 to 12 actions.";
    for (auto& item:items) {
        auto& t=item.target;
        if (t.empty() || t.size()>2048 || t.find_first_of(L"\r\n")!=t.npos) return L"Enter a target for each command.";
        switch (item.kind) {
        case Kind::Builtin:
            if (std::none_of(std::begin(builtins),std::end(builtins),[&](auto b){return t==b.id;}))
                return L"Unknown built-in action: "+t;
            break;
        case Kind::Website:
            if (!(t.rfind(L"https://",0)==0 || t.rfind(L"http://",0)==0) ||
                t.size()<=t.find(L"://")+3 || t.find_first_of(L" \t")!=t.npos)
                return L"Enter an http or https URL.";
            break;
        case Kind::Keys:
            if (keyCodes(t).empty()) return L"Use a combination such as Win+V or Ctrl+Shift+Esc.";
            break;
        case Kind::Installed: break; // The identifier is resolved against the current Apps folder at launch.
        case Kind::Folder: case Kind::Program:
            if (PathIsRelativeW(expand(t).c_str()) || t.find(L'"')!=t.npos)
                return L"Choose an absolute path without arguments.";
            break;
        default: return L"Unsupported command type.";
        }
    }
    return {};
}
std::wstring runAction(const radial::Entry& entry) {
    auto error=validateAction(entry);
    if (!error.empty()) return error;
    for (auto& item:sequenceSteps(entry)) {
        if (item.kind==Kind::Keys) {
            error=sendKeys(item.target);
            if (!error.empty()) return error;
            continue;
        }
        if (item.kind==Kind::Installed) {
            error=openInstalledApp(item.target);
            if(!error.empty()) return error;
            continue;
        }
        auto target=item.kind==Kind::Builtin?resolve(item.target):item.target;
        if (item.kind==Kind::Folder || item.kind==Kind::Program) {
            target=expand(target);
            if (!present(target)) return L"Path unavailable: "+target;
        }
        if (target.empty()) return L"Could not find "+item.target+L". Choose another target in Menu editor.";
        SHELLEXECUTEINFOW info{};
        info.cbSize=sizeof(info);
        info.fMask=SEE_MASK_FLAG_NO_UI;
        info.lpFile=target.c_str();
        info.nShow=SW_SHOWNORMAL;
        if (!ShellExecuteExW(&info)) return L"Could not open "+target+L". Check its app or path in Menu editor.";
    }
    return {};
}
}
