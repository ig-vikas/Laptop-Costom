#include "fan.h"

namespace lc::radial {
bool Painter::deviceWedge(const Entry& entry,const Frame& frame,float angle,bool active) {
    auto key=device::control(entry);
    if(key==device::Control::none) return false;
    const auto& theme=profile.colors();
    const int v=frame.devices.value[device::index(key)];
    const bool bar=device::slider(key);
    const float tilt=angle-90;
    const float c=std::cos(tilt*radians),s=std::sin(tilt*radians);
    const auto center=polar(338,angle);
    rt->SetTransform(D2D1::Matrix3x2F(c,s,-s,c,center.x,center.y)*base);
    unsigned ink=theme.text;
    unsigned surface=profile.theme?theme.panel:mix(theme.panel,theme.background,30);
    unsigned accent=entry.accent?entry.accent:profile.theme?theme.accent:theme.light;
    auto box=[&](float x,float y,float w,float h,unsigned fill,float radius){
        color(fill);rt->FillRoundedRectangle(D2D1::RoundedRect({x,y,x+w,y+h},radius,radius),brush);
    };
    const float height=std::min(37.f,pitch(frame.category,profile)*5.f);
    paper({-86,-height*.5f,86,height*.5f},surface,active?accent:theme.edge,active?1.6f:1.f,opacity);
    if(bar && v>=0) {
        constexpr float left=device::trackBegin-338,right=device::trackEnd-338,y=device::trackOffset;
        const float knob=left+(right-left)*v/100.f;
        box(left,y-2,right-left,4,mix(surface,ink,38),2);
        if(v) box(left,y-2,knob-left,4,accent,2);
        circle(knob,y,5.3f,ink);circle(knob,y,3.6f,theme.light);
    }
    if(!bar && v>=0) {
        box(43,-8,32,16,v?accent:mix(surface,ink,40),8);
        circle(v?67.f:51.f,0,5.5f,v?surface:theme.panel);
    }
    rt->SetTransform(base);
    auto write=[&](const std::wstring& str,float along,float across,float width,Face face,unsigned color){
        text(str.c_str(),face,center.x+c*along-s*across,center.y+s*along+c*across,width,tilt,color);
    };
    auto state=v==device::loading?L"Loading":v==device::pending?L"Switching":v<0?L"Settings":v?L"On":L"Off";
    if(bar && v>=0) {
        write(entry.label,-30,-6,94,label,ink);
        const bool muted=key==device::Control::volume && frame.devices.muted;
        write((muted?std::wstring(L"Muted "):L"")+std::to_wstring(v)+L"%",48,-6,65,hint,ink);
    } else {
        write(entry.label,-35,0,93,label,ink);
        write(state,v>=0?23.f:47.f,0,v>=0?35.f:65.f,hint,ink);
    }
    return true;
}
}
