// Exercise the normal launcher message path with preview writes isolated from hardware.
void testDeviceControls(HWND icon,POINT center) {
    using namespace radial;
    const float scale=GetDpiForWindow(icon)/96.f;
    auto position=[&](float distance,float angle,float offset=0.f) {
        auto p=polar(distance,angle),n=polar(offset,angle+90);
        POINT pt{center.x+LONG(std::lround((p.x+n.x)*scale)),center.y+LONG(std::lround((p.y+n.y)*scale))};
        ScreenToClient(icon,&pt);return pt;
    };
    auto press=[&](POINT pt) {
        auto l=MAKELPARAM(pt.x,pt.y);
        send(icon,WM_LBUTTONDOWN,MK_LBUTTON,l);send(icon,WM_LBUTTONUP,0,l);
    };
    // WM_PRINTCLIENT draws the launcher's actual cached pixels.
    auto pixel=[&](POINT pt) {
        RECT rect{};GetClientRect(icon,&rect);
        HDC screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
        HBITMAP bitmap=CreateCompatibleBitmap(screen,rect.right,rect.bottom);
        HGDIOBJ old=SelectObject(dc,bitmap);
        check(PrintWindow(icon,dc,PW_CLIENTONLY|PW_RENDERFULLCONTENT)!=FALSE,"Could not sample menu pixels");
        auto value=GetPixel(dc,pt.x,pt.y);
        SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);ReleaseDC(nullptr,screen);
        return value;
    };
    press(position(160,63));
    Sleep(250);
    for(int i=0;i<4;++i) {
        float mid=start(3)+(i+.5f)*pitch(3);
        if(i<2) {
            auto knob=position(338+67,mid);
            press(knob);auto a=pixel(knob);
            press(knob);auto b=pixel(knob);
            press(knob);auto c=pixel(knob);
            if(a==CLR_INVALID || a==b || c!=a) {
                wchar_t text[96]{};GetWindowTextW(icon,text,96);
                std::fprintf(stderr,"Radio %d sample %ld,%ld: %lx %lx %lx; menu %ls\n",i,knob.x,knob.y,a,b,c,text);
                snapshot(icon,L"device-input-failure.bmp");
            }
            check(a!=CLR_INVALID && b!=a && c==a,"Radio switch did not toggle on both presses");
        } else {
            auto low=position(device::trackBegin,mid,device::trackOffset);
            auto high=position(device::trackEnd,mid,device::trackOffset);
            auto middle=position(337,mid,device::trackOffset);
            press(low);auto empty=pixel(middle);
            send(icon,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(low.x,low.y));
            send(icon,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(high.x,high.y));
            auto full=pixel(middle);
            send(icon,WM_LBUTTONUP,0,MAKELPARAM(high.x,high.y));
            check(full!=CLR_INVALID && full!=empty && pixel(middle)==full,"Dragging slider did not update and retain its fill");
        }
    }
    std::puts("PASS Desktop Device wedges: both sliders dragged and both radio switches toggled in Preview");
}
