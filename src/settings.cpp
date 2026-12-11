#include "settings.h"
#include "fan.h"
#include "actions.h"
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <cstdint>
#include <string_view>

namespace lc {
Settings::Settings() {
    // Use the current user's local profile. Tests give their child a private profile.
    wchar_t base[32768];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, ARRAYSIZE(base));
    if (n && n < ARRAYSIZE(base)) {
        directory = std::wstring(base, n) + L"\\Laptop Custom";
        file = directory + L"\\settings.json";
    }
    std::uint64_t key = 14695981039346656037ULL;
    for (wchar_t c : directory) {
        key = (key ^ static_cast<std::uint16_t>(c)) * 1099511628211ULL;
    }
    instance = L"LaptopCustom." + std::to_wstring(key);
}

namespace {
using namespace winrt::Windows::Data::Json;
using namespace radial;
using std::wstring;
void number(JsonObject& o,const wchar_t* key,int v){o.SetNamedValue(key,JsonValue::CreateNumberValue(v));}
void string(JsonObject& o,const wchar_t* key,const wstring& v){o.SetNamedValue(key,JsonValue::CreateStringValue(v));}
void boolean(JsonObject& o,const wchar_t* key,bool v){o.SetNamedValue(key,JsonValue::CreateBooleanValue(v));}
int integer(const JsonObject& o,const wchar_t* key,int low,int high) {
    double v=o.GetNamedNumber(key);
    if(!(v>=low && v<=high && std::floor(v)==v)) throw winrt::hresult_invalid_argument();
    return int(v);
}
wstring stringValue(const JsonObject& o,const wchar_t* key) {
    auto value=o.GetNamedString(key);
    if(wmemchr(value.data(),0,value.size())) throw winrt::hresult_invalid_argument();
    return {value.data(),value.size()};
}
JsonObject encode(const Profile& p,bool enabled) {
    JsonObject root;number(root,L"artRevision",2);number(root,L"version",1);boolean(root,L"radialMenuEnabled",enabled);number(root,L"theme",p.theme);
    for(auto r:ranges) number(root,r.key,p.*r.field);
    for(auto f:flags) boolean(root,f.key,p.*f.field);
    JsonArray themes,menu;
    for(auto& t:p.themes) {
        JsonObject o;
        for(auto sw:swatches) number(o,sw.key,t.*sw.field);
        number(o,L"mark",t.mark);string(o,L"image",t.image);themes.Append(o);
    }
    for(auto& c:p.menu){
        JsonObject o;string(o,L"name",c.label);string(o,L"icon",c.symbol);number(o,L"accent",c.accent);
        JsonArray entries;
        for(auto& e:c.items) {
            JsonObject j;string(j,L"name",e.label);string(j,L"target",e.target);string(j,L"hint",e.hint);
            number(j,L"kind",int(e.kind));number(j,L"accent",e.accent);string(j,L"icon",e.symbol);entries.Append(j);
        }
        o.SetNamedValue(L"items",entries);menu.Append(o);
    }
    root.SetNamedValue(L"themes",themes);root.SetNamedValue(L"menu",menu);return root;
}
void decode(const JsonObject& root,Profile& p) {
    if(root.Size()==1 && root.HasKey(L"radialMenuEnabled")) return;
    integer(root,L"version",1,1);p.theme=integer(root,L"theme",0,1);
    for(auto r:ranges) p.*r.field=integer(root,r.key,r.low,r.high);
    for(auto f:flags) p.*f.field=root.GetNamedBoolean(f.key);
    auto themes=root.GetNamedArray(L"themes"), menu=root.GetNamedArray(L"menu");
    if(themes.Size()!=2 || menu.Size()<2 || menu.Size()>7) throw winrt::hresult_invalid_argument();
    for(int i=0;i<2;++i) {
        auto o=themes.GetObjectAt(i);auto& t=p.themes[i];
        for(auto sw:swatches) t.*sw.field=integer(o,sw.key,0,0xffffff);
        if(i==1 && !root.HasKey(L"artRevision")) {
            const Palette legacy{0x090909,0x171313,0x492426,0xd92332,0xffbf32,0xfff3d6,0x268acb,0xff3948};
            if(std::all_of(std::begin(swatches),std::end(swatches),[&](auto sw){return t.*sw.field==legacy.*sw.field;}))
                t=preset(1);
        }
        t.mark=integer(o,L"mark",0,3);t.image=stringValue(o,L"image");
    }
    p.menu.clear();
    for(auto v:menu) {
        auto o=v.GetObject();Category c{stringValue(o,L"name"),stringValue(o,L"icon"),{},unsigned(integer(o,L"accent",0,0xffffff))};
        auto entries=o.GetNamedArray(L"items");
        if(!entries.Size() || entries.Size()>8) throw winrt::hresult_invalid_argument();
        for(auto ev:entries) {
            auto e=ev.GetObject();
            c.items.push_back({stringValue(e,L"name"),stringValue(e,L"target"),stringValue(e,L"hint"),
                    Kind(integer(e,L"kind",0,int(Kind::Installed))),unsigned(integer(e,L"accent",0,0xffffff)),stringValue(e,L"icon")});
        }
        p.menu.push_back(std::move(c));
    }
}
}
std::wstring invalidProfile(const radial::Profile& p) {
    for(auto r:ranges) if(p.*r.field<r.low || p.*r.field>r.high)
        return std::wstring(r.title)+L" must be between "+std::to_wstring(r.low)+L" and "+std::to_wstring(r.high)+L".";
    if(!p.hoverOpen && !p.clickOpen) return L"Enable opening on hover or click.";
    for(auto& t:p.themes) if(!radial::validIcon(t.image) || (t.mark==2 && t.image.empty())) return L"Invalid center image.";
    for(auto& c:p.menu) {
        if(c.label.find_first_not_of(L" \t")==c.label.npos || c.label.size()>24 || c.symbol.size()>8) return L"Enter a category name of 1 to 24 characters and a valid icon.";
        for(auto& e:c.items) {
            if(e.label.find_first_not_of(L" \t")==e.label.npos || e.label.size()>36 || e.hint.size()>36 || e.symbol.size()>8 || e.target.size()>16000) return L"Check command names, icons, hints and targets.";
            auto error=validateAction(e);if(!error.empty()) return c.label+L" / "+e.label+L"\n"+error;
        }
    }
    return {};
}
DWORD readProfile(const std::wstring& path,radial::Profile& p,bool& enabled) {
    HANDLE in=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(in==INVALID_HANDLE_VALUE) return GetLastError();
    LARGE_INTEGER size{};
    if(!GetFileSizeEx(in,&size) || size.QuadPart<=0 || size.QuadPart>4*1024*1024) {CloseHandle(in);return ERROR_INVALID_DATA;}
    std::string data(size_t(size.QuadPart),'\0');DWORD got{};
    bool ok=ReadFile(in,data.data(),DWORD(data.size()),&got,nullptr)!=FALSE;
    CloseHandle(in);if(!ok || got!=data.size()) return ERROR_READ_FAULT;
    try {
        if(data.compare(0,3,"\xef\xbb\xbf")==0) data.erase(0,3);
        auto root=JsonObject::Parse(winrt::to_hstring(data));
        bool on=root.GetNamedBoolean(L"radialMenuEnabled");
        radial::Profile next;decode(root,next);
        if(!invalidProfile(next).empty()) return ERROR_INVALID_DATA;
        p=std::move(next);enabled=on;return 0;
    } catch(...) {return ERROR_INVALID_DATA;}
}
DWORD writeProfile(const std::wstring& path,const radial::Profile& p,bool enabled) {
    std::string data;
    try {data=winrt::to_string(encode(p,enabled).Stringify());} catch(...) {return ERROR_INVALID_DATA;}
    auto temp=path+L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())+L".tmp";
    HANDLE out=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(out==INVALID_HANDLE_VALUE) return GetLastError();
    DWORD done{},error{};
    if(!WriteFile(out,data.data(),DWORD(data.size()),&done,nullptr)) error=GetLastError();
    else if(done!=data.size()) error=ERROR_WRITE_FAULT;
    else if(!FlushFileBuffers(out)) error=GetLastError();
    CloseHandle(out);
    if(!error && !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) error=GetLastError();
    if(error) DeleteFileW(temp.c_str());
    return error;
}
DWORD Settings::load() {
    if(file.empty()) return ERROR_BAD_PATHNAME;
    DWORD e=readProfile(file,profile,enabled);
    return e==ERROR_FILE_NOT_FOUND || e==ERROR_PATH_NOT_FOUND ? 0:e;
}
static DWORD signIn(bool on) {
    constexpr wchar_t key[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    if(!on) {
        auto e=RegDeleteKeyValueW(HKEY_CURRENT_USER,key,L"LaptopCustom");
        return e==ERROR_FILE_NOT_FOUND?0:e;
    }
    wchar_t exe[32768]{};
    if(!GetModuleFileNameW(nullptr,exe,ARRAYSIZE(exe))) return GetLastError();
    const auto value=L"\""+std::wstring(exe)+L"\" --background";
    return RegSetKeyValueW(HKEY_CURRENT_USER,key,L"LaptopCustom",REG_SZ,value.c_str(),DWORD((value.size()+1)*sizeof(wchar_t)));
}
static DWORD persist(Settings& s,const radial::Profile& p,bool next) {
    if(s.file.empty()) return ERROR_BAD_PATHNAME;
    if(!CreateDirectoryW(s.directory.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return GetLastError();
    const bool prev=s.enabled && s.profile.startup,after=next && p.startup;
    if(prev!=after) if(auto e=signIn(after)) return e;
    auto result=writeProfile(s.file,p,next);
    if(result && prev!=after) signIn(prev);
    if(!result) {s.profile=p;s.enabled=next;}
    return result;
}
DWORD Settings::save(bool next) {return persist(*this,profile,next);}
DWORD Settings::apply(const radial::Profile& next) {return persist(*this,next,enabled);}
}
