#pragma once
#include "radial.h"
#include <windows.h>
#include <memory>

namespace lc::device {
enum class Control { volume, brightness, bluetooth, wifi, none };
inline constexpr int loading=-2, unavailable=-1, pending=-3, blocked=-4;
inline constexpr UINT updated=WM_APP+65;
inline constexpr float trackBegin=265,trackEnd=411,trackOffset=9;
inline Control control(const radial::Entry& e) {
    if(e.kind!=radial::Kind::Builtin) return Control::none;
    if(e.target==L"volume") return Control::volume;
    if(e.target==L"brightness" || e.target==L"display") return Control::brightness;
    if(e.target==L"bluetooth") return Control::bluetooth;
    if(e.target==L"wifi") return Control::wifi;
    return Control::none;
}
inline bool slider(Control c){return c==Control::volume || c==Control::brightness;}
inline int index(Control c){return static_cast<int>(c);}
inline radial::Point local(radial::Point p,float angle) {
    const auto axis=radial::polar(1,angle),across=radial::polar(1,angle+90);
    return {p.x*axis.x+p.y*axis.y,p.x*across.x+p.y*across.y};
}
inline int percent(float projection) {
    return static_cast<int>(std::round(100*std::clamp((projection-trackBegin)/(trackEnd-trackBegin),0.f,1.f)));
}
inline bool onTrack(radial::Point localPoint) {
    return localPoint.x>=trackBegin-8 && localPoint.x<=trackEnd+8 && std::abs(localPoint.y-trackOffset)<=10;
}
struct Values {
    std::array<int,4> value{loading,loading,loading,loading};
    bool muted=false;
};
inline Values example(){return {{55,65,0,1},false};}
class Controller {
    struct State;
    std::shared_ptr<State> state;
public:
    explicit Controller(HWND owner);
    ~Controller();
    void refresh();
    void set(Control key,int value);
    Values snapshot() const;
};
// Synchronous operations used only on a COM worker or by the hardware probe.
int level(Control key,int requested=-1,bool* muted=nullptr);
std::array<int,2> radios();
}
