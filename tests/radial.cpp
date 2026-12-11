#include "fan.h"
#include "desktop.h"
#include <objbase.h>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace lc::radial;
namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void geometry() {
    HWND application = CreateWindowW(L"STATIC",L"Visibility test",WS_POPUP,
          0,0,1920,1080,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    check(application!=nullptr,"Missing test window");
    const bool ordinary = lc::desktopAllowsLauncher(application,nullptr,{0,0});
    DestroyWindow(application);
    check(!ordinary && !lc::desktopAllowsLauncher(nullptr,nullptr,{0,0}) &&
           !lc::desktopAllowsLauncher(FindWindowW(L"Shell_TrayWnd",nullptr),nullptr,{0,0}),
          "Launcher allowed outside Explorer desktop");
    check(lc::desktopAllowsLauncher(GetShellWindow(),nullptr,{0,0}),
          "Launcher unavailable on Explorer desktop");
    std::puts("PASS Visibility rule for Explorer desktop, application, taskbar and no foreground");
    check(hit({0,0},false,-1).zone==Zone::center,"Missing hub");
    check(hit({27,0},false,-1).zone==Zone::outside,"Collapsed icon intercepts desktop");
    check(hit({-2,-100},true,1).zone==Zone::outside,"Left of fan");
    check(hit({100,2},true,1).zone==Zone::outside,"Below fan");
    check(hit({0,-96},true,-1)==Hit{Zone::category,0},"Top boundary");
    check(hit({96,0},true,-1)==Hit{Zone::category,groupCount-1},"Bottom boundary");
    check(hit(polar(35,45),true,-1).zone==Zone::bridge,"Hub handoff");
    check(hit(polar(outer+1,45),true,2).zone==Zone::outside,"Outside rim");
    check(hit(polar(300,45),true,-1).zone==Zone::outside,"No submenu yet");
    int commands = 0;
    for (int group=0;group<groupCount;++group) {
        check(start(group)>=0 && start(group)+spread<=90,"Submenu escapes quadrant");
        for (float fraction : {.01f,.5f,.99f}) {
            const float a = (group+fraction)*step;
            for (float r : {inner+.1f,155.f,divider-.1f})
                check(hit(polar(r,a),true,group)==Hit{Zone::category,group},"Category mismatch");
            check(hit(polar(divider+2,a),true,group).zone==Zone::bridge,"Broken handoff");
        }
        for (int item=0;item<groups[group].count();++item) {
            ++commands;
            for (float fraction : {.01f,.5f,.99f}) {
                float a = start(group)+(item+fraction)*pitch(group);
                for (float r : {secondary+.1f,350.f,outer-.1f})
                    check(hit(polar(r,a),true,group)==Hit{Zone::command,item},"Item mismatch");
            }
        }
    }
    check(commands==25 && groupCount==5 && step==18.f,"Unexpected menu layout");
    for (float dpi : {96.f,120.f,144.f,192.f,240.f,288.f})
        for (float height : {480.f,600.f,720.f,1080.f,2160.f}) {
            float scale = fit(dpi,height);
            check(std::ceil(scale*(outer+5))+std::round(inset*scale)<=height,"Clipped fan");
            check(std::round(inset*scale)>std::ceil(margin*scale),"Icon overlaps taskbar");
        }
    check(ease(0)==0 && ease(1)==1 && ease(.5f)>.5f,"Invalid transition endpoints");
    std::puts("PASS Five categories, 25 commands, inner/outer boundaries, 30 work-area and scale combinations");
}
struct Pixels {
    int w,h;
    std::uint32_t* buffer;
    const Surface& surface;
    float scale;
    Pixels(const Surface& image, float ratio) : w(image.size.cx),h(image.size.cy),surface(image),scale(ratio) {
        GdiFlush();
        BITMAP desc{};
        check(GetObjectW(image.bitmap,sizeof(desc),&desc)!=0 && desc.bmBits,"Could not inspect pixels");
        buffer = static_cast<std::uint32_t*>(desc.bmBits);
    }
    unsigned alpha(Point p) const {
        const int x = surface.origin.x+static_cast<int>(std::round(p.x*scale));
        const int y = surface.origin.y+static_cast<int>(std::round(p.y*scale));
        check(x>=0 && y>=0 && x<w && y<h,"Pixel outside bitmap");
        return buffer[y*w+x]>>24;
    }
    void save(const std::string& path) const {
        BITMAPINFOHEADER head{};
        head.biSize = sizeof(head);
        head.biWidth = w;
        head.biHeight = -h;
        head.biBitCount = 32;
        head.biPlanes = 1;
        BITMAPFILEHEADER file{};
        file.bfType = 0x4d42;
        file.bfOffBits = sizeof(file)+sizeof(head);
        file.bfSize = file.bfOffBits+w*h*4;
        std::ofstream out(path,std::ios::binary);
        out.write(reinterpret_cast<const char*>(&file),sizeof(file));
        out.write(reinterpret_cast<const char*>(&head),sizeof(head));
        out.write(reinterpret_cast<const char*>(buffer),w*h*4);
        check(out.good(),"Failed to save preview");
    }
};
void rendering() {
    Painter painter;
    check(painter.init(),"Renderer failed to initialize");
    Surface canvas;
    for (float scale : {1.f,1.25f,1.5f,2.f}) {
        check(canvas.resize(scale,margin,margin) && painter.draw(canvas,scale,{}),"Idle icon failure");
        Pixels idle(canvas,scale);
        if(scale==2.f) idle.save("panther-icon.bmp");
        check(idle.alpha({0,0})==255 && idle.alpha({25,25})==0,"Hub transparency");
        check(canvas.resize(scale,outer+5,outer+5),"Fan surface failure");
        for (int g=0;g<groupCount;++g) {
            Frame state{g,2,1,1};
            check(painter.draw(canvas,scale,state),"Fan render failure");
            Pixels fan(canvas,scale);
            check(fan.alpha({400,-400})==0,"Invisible rectangle blocks mouse");
            check(fan.alpha(polar(37,45))>0,"Gap at hub");
            check(fan.alpha(polar(235,(g+.5f)*step))>0,"Gap between rings");
            for (int k=0;k<groupCount;++k)
                check(fan.alpha(polar(135,(k+.5f)*step))>245,"Missing category");
            for (int k=0;k<groups[g].count();++k)
                check(fan.alpha(polar(327,start(g)+(k+.5f)*pitch(g)))>245,"Missing command");
            if (scale==1.25f) fan.save("fan-"+std::to_string(g)+".bmp");
        }
    }
    Profile second;
    second.theme=1;
    Painter ocean(second);
    check(ocean.init() && canvas.resize(1.25f,outer+5,outer+5) &&
        ocean.draw(canvas,1.25f,{1,2,1,1}),"Straw Hat theme failed");
    Pixels(canvas,1.25f).save("straw-hat.bmp");
    check(ocean.draw(canvas,1.25f,{3,2,1,1}),"Device controls failed to render");
    Pixels(canvas,1.25f).save("device-controls.bmp");
    for(float ratio:{1.f,1.25f,1.5f,2.f}) {
        check(canvas.resize(ratio,margin,margin) && ocean.draw(canvas,ratio,{}),"Straw Hat icon failed");
        if(ratio==2.f) Pixels(canvas,ratio).save("straw-hat-icon.bmp");
    }
    std::puts("PASS Native rendering at 100%, 125%, 150% and 200%, transparency and connected hover paths");
}
}
int wmain() {
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 1;
    struct Scope { ~Scope() { CoUninitialize(); } } scope;
    try { geometry(); rendering(); return 0; }
    catch (const std::exception& e) { std::fprintf(stderr,"FAIL %s\n",e.what()); return 1; }
}
