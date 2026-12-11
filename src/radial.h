#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace lc::radial {
constexpr float pi = 3.14159265359f, radians = pi/180.f;
constexpr float spread = 48.f, hub = 26, inner = 48, divider = 232, secondary = 238, outer = 438;
constexpr float inset = 42, margin = 32;
constexpr int hoverMs = 100, openMs = 150, subMs = 100, leaveMs = 300, closeMs = 120;
constexpr int switchMs = 75, feedbackMs = 1200;
enum class Kind { Builtin, Program, Folder, Website, Keys, Sequence, Installed };
inline constexpr const wchar_t* kinds[]{L"Built-in action",L"App or file",L"Folder",L"Website",L"Key combination",L"Sequence",L"Installed app"};
struct Entry {
    std::wstring label, target, hint{};
    Kind kind = Kind::Builtin;
    unsigned accent = 0;
    std::wstring symbol{};
};
struct Category {
    std::wstring label, symbol;
    std::vector<Entry> items;
    unsigned accent = 0;
    int count() const { return static_cast<int>(items.size()); }
};
inline const std::vector<Category> groups = {
    {L"Apps", L"\ue80a", {{L"Browser",L"browser"},{L"VS Code",L"code"},{L"Terminal",L"terminal"},
        {L"Calculator",L"calculator"},{L"ChatGPT",L"https://chatgpt.com/",L"",Kind::Website}}},
    {L"Files", L"\ue838", {{L"Downloads",L"downloads"},{L"Documents",L"documents"},
        {L"Projects",L"projects"},{L"Screenshots",L"screenshots"},{L"Recordings",L"recordings"}}},
    {L"Windows", L"\ue7f4", {{L"Task Manager",L"taskmanager",L"Ctrl + Shift + Esc"},
        {L"Clipboard",L"Win+V",L"Win + V",Kind::Keys},{L"Task view",L"Win+Tab",L"Win + Tab",Kind::Keys},
        {L"New desktop",L"Win+Ctrl+D",L"Win + Ctrl + D",Kind::Keys},{L"Project",L"Win+P",L"Win + P",Kind::Keys}}},
    {L"Device", L"\ue9e9", {{L"Bluetooth",L"bluetooth"},{L"Wi-Fi",L"wifi"},{L"Brightness",L"display"},
        {L"Volume",L"volume"},{L"Sound output",L"sound"}}},
    {L"Modes", L"\ue945", {{L"Coding",L"code\nterminal",L"",Kind::Sequence},
        {L"Study",L"notepad\nclock",L"",Kind::Sequence},{L"Gaming",L"gaming\ngamebar",L"",Kind::Sequence},
        {L"Presentation",L"display\nkeys:Win+P",L"",Kind::Sequence},{L"Meeting",L"calendar\nsound",L"",Kind::Sequence}}}
};
struct Palette {
    unsigned background,panel,edge,accent,light,text,muted,active;
    std::wstring image{}; // Base64 of a bounded 160 x 160 premultiplied BGRA thumbnail.
    int mark = 0;
};
inline Palette preset(int index) {
    if (index==1) return {0xe4e5cd,0xfff3d6,0x585d4c,0xb64d38,0xe5b954,0x26342d,0x578d88,0xdf7550,{},1};
    return {0x090810,0x18141f,0x412e59,0x9634f2,0xd295ff,0xf8f3ff,0xc4b2da,0x4e2184,{},0};
}
inline unsigned mix(unsigned a,unsigned b,int percent) {
    unsigned value=0;
    for(int shift : {0,8,16}) {
        unsigned x=(a>>shift)&255, y=(b>>shift)&255;
        value |= ((x*(100-percent)+y*percent)/100)<<shift;
    }
    return value;
}
struct Profile {
    std::vector<Category> menu = groups;
    std::array<Palette,2> themes{preset(0),preset(1)};
    int theme=0, size=100, center=52, opacity=100, spacing=2, font=100, icons=100;
    int x=16,y=16, border=15, glow=45;
    int hover=hoverMs, opening=openMs, submenu=subMs, leave=leaveMs, closing=closeMs;
    bool hints=true, animate=true, battery=true, hoverOpen=true, clickOpen=true;
    bool upright=false, startup=false, preview=false;
    int precision=75;
    const Palette& colors() const {return themes[theme];}
    int count() const {return static_cast<int>(menu.size());}
    float angle() const {return 90.f/count();}
};
inline const Profile standard{};
inline constexpr int groupCount=5;
inline constexpr float step=90.f/groupCount;
struct Point {float x,y;};
inline Point polar(float r,float degrees) {
    float angle=degrees*radians;
    return {r*std::sin(angle),-r*std::cos(angle)};
}
inline float start(int category,const Profile& p=standard) {
    return std::clamp((category+.5f)*p.angle()-spread*.5f,0.f,90.f-spread);
}
inline float pitch(int category,const Profile& p=standard) {return spread/p.menu[category].count();}
inline float fit(float dpi,float available) {return std::min(dpi/96.f,available/(inset+outer+12));}
enum class Zone {outside,center,bridge,category,command};
struct Hit {
    Zone zone=Zone::outside;
    int index=-1;
    bool operator==(Hit other) const {return zone==other.zone && index==other.index;}
};
inline Hit hit(Point point,bool expanded,int category,const Profile& p=standard) {
    float r=std::hypot(point.x,point.y);
    if (r<=p.center*.5f) return {Zone::center};
    if (!expanded || point.x<-.01f || point.y>.01f) return {};
    if (r<inner) return {Zone::bridge};
    float a=std::clamp(std::atan2(point.x,-point.y)/radians,0.f,90.f);
    if (r<=divider) return {Zone::category,std::min(p.count()-1,static_cast<int>(a/p.angle()))};
    if (category<0 || category>=p.count() || r>outer) return {};
    float relative=a-start(category,p);
    if (relative<0 || relative>spread) return {};
    if (r<secondary) return {Zone::bridge};
    return {Zone::command,std::min(p.menu[category].count()-1,static_cast<int>(relative/pitch(category,p)))};
}
inline float ease(float t) {
    float remaining=1.f-std::clamp(t,0.f,1.f);
    return 1.f-remaining*remaining*remaining;
}
}
