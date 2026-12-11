#include "fan.h"
#include <wincodec.h>
#include <wrl/client.h>

namespace lc::radial {
using namespace D2D1;
using Microsoft::WRL::ComPtr;

bool Painter::prepareLandscape() {
    if (landscape) return true;
    HRSRC res=FindResourceW(nullptr,MAKEINTRESOURCEW(3),RT_RCDATA);
    if(!res) return false;
    auto data=static_cast<BYTE*>(LockResource(LoadResource(nullptr,res)));
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    ComPtr<ID2D1Bitmap> bitmap;
    if(!data || FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic))) ||
       FAILED(wic->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(data,SizeofResource(nullptr,res))) ||
       FAILED(wic->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder)) ||
       FAILED(decoder->GetFrame(0,&frame)) || FAILED(wic->CreateFormatConverter(&converter)) ||
       FAILED(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)) ||
       FAILED(rt->CreateBitmapFromWicBitmap(converter.Get(),bitmap.GetAddressOf())) ||
       FAILED(rt->CreateBitmapBrush(bitmap.Get(),&landscape))) return false;
    auto size=bitmap->GetSize();
    landscape->SetTransform(Matrix3x2F::Scale(outer/size.width,outer/size.height)*Matrix3x2F::Translation(0,-outer));
    return true;
}

// Cream paper slips follow the radius, leaving the landscape visible on either side.
void Painter::paperLabel(const std::wstring& title,Face face,float radius,float angle,float tilt,
                        float available,float offset,bool selected,unsigned accent) {
    const auto& p=profile.colors();
    const auto pos=polar(radius,angle),cross=polar(offset,angle+90);
    const float x=pos.x+cross.x,y=pos.y+cross.y;
    float desired=available;
    ComPtr<IDWriteTextLayout> layout;
    if(SUCCEEDED(fonts->CreateTextLayout(title.data(),UINT32(title.size()),faces[face],1000,80,&layout))) {
        DWRITE_TEXT_METRICS metrics{};
        if(SUCCEEDED(layout->GetMetrics(&metrics))) desired=std::clamp(metrics.width*profile.font/100.f+17.f,30.f,available);
    }
    const float c=std::cos(tilt*radians),s=std::sin(tilt*radians);
    rt->SetTransform(Matrix3x2F(c,s,-s,c,x,y)*base);
    const float half=desired*.5f;
    const float h=std::min(14.f,10.f*profile.font/100.f+2);
    paper(RectF(-half+1.4f,-h+2,half+1.4f,h+2),p.edge,0,0,opacity*.65f);
    paper(RectF(-half,-h,half,h),selected?mix(p.panel,accent,53):p.panel,p.edge,selected?1.55f:1.f,opacity);
    if(selected) {
        color(p.accent);rt->DrawLine({-half+3,-h+3},{-half+3,h-3},brush,1.6f);
    }
    rt->SetTransform(base);
    text(title.c_str(),face,x,y,desired-10,tilt,p.text);
}

void Painter::coastalFan(const Frame& frame) {
    const auto& p=profile.colors();
    const auto original=base;
    const float grow=.82f+.18f*frame.open;
    base=Matrix3x2F::Scale(grow,grow)*original;
    rt->SetTransform(base);
    const bool painted=prepareLandscape();
    const float gap=profile.spacing*.09f;
    auto point=[](float r,float a){auto q=polar(r,a);return Point2F(q.x,q.y);};
    auto rib=[&](float r0,float r1,float a,float width) {
        color(p.edge);rt->DrawLine(point(r0,a),point(r1,a),brush,width+1.15f);
        color(mix(p.light,p.panel,37));rt->DrawLine(point(r0,a),point(r1,a),brush,width);
    };
    auto sheet=[&](float lo,float hi,float a,float b,int index) {
        sector(lo,hi,a,b,p.panel,p.edge,1.f,1,painted);
        if(index%2) sector(lo+.6f,hi-.6f,a+.07f,b-.07f,p.edge,0,1,.11f);

    };
    opacity=profile.opacity/100.f*frame.open;
    sector(profile.center/2.f-1,inner,0,90,mix(p.light,p.panel,52),p.edge);
    const float wedgeAngle=profile.angle();
    for(int i=0;i<profile.count();++i) {
        auto& group=profile.menu[i];
        const float a=i*wedgeAngle,b=a+wedgeAngle,mid=(a+b)/2;
        const bool active=i==frame.category;
        sheet(inner,divider,a,b,i);
        rib(profile.center/2.f,divider-1,a,std::max(.8f,1.f+gap));
        if(i==profile.count()-1) rib(profile.center/2.f,divider-1,b,1.25f);
        auto ink=group.accent?group.accent:p.light;
        if(active) {
            sector(divider-8,divider-4,a+.6f,b-.6f,p.accent);
            sector(divider-4,divider-2,a+.6f,b-.6f,ink);
        }
        auto pin=polar(74,mid);
        circle(pin.x,pin.y,9.4f,active?p.light:mix(p.panel,p.muted,40));circle(pin.x,pin.y,9.4f,p.edge,.95f);
        text(group.symbol.c_str(),glyph,pin.x,pin.y,16,0,p.text);
        bool flat=profile.upright && mid>50;
        paperLabel(group.label,heading,128,mid,flat?0:mid-90,flat?std::min(95.f,wedgeAngle*4.f):107.f,0,active,ink);
    }
    if(frame.category>=0 && frame.submenu>0) {
        float first=start(frame.category,profile),stepOut=pitch(frame.category,profile);
        auto& entries=profile.menu[frame.category].items;
        opacity*=frame.submenu;
        sector(divider,secondary+1,first,first+spread,mix(p.panel,p.light,42),p.edge);
        for(int i=0;i<int(entries.size());++i) {
            const auto& entry=entries[i];
            float a=first+i*stepOut,b=a+stepOut,mid=(a+b)/2;
            bool active=i==frame.item;
            sheet(secondary,outer,a,b,i);
            rib(secondary,outer-1,a,1.1f+gap);
            if(i==int(entries.size())-1) rib(secondary,outer-1,b,1.2f);
            unsigned ink=entry.accent?entry.accent:p.light;
            if(active) {
                sector(outer-8,outer-4,a+.4f,b-.4f,p.accent);
                sector(outer-4,outer-2,a+.4f,b-.4f,ink);
            }
            if(deviceWedge(entry,frame,mid,active)) continue;
            const bool hintOn=profile.hints && !entry.hint.empty();
            if(!entry.symbol.empty()) {
                auto pos=polar(secondary+19,mid);circle(pos.x,pos.y,10,p.panel);
                text(entry.symbol.c_str(),glyph,pos.x,pos.y,17,0,p.text);
            }
            paperLabel(entry.label,label,338,mid,mid-90,entry.symbol.empty()?169.f:137.f,hintOn?-8.f:0.f,active,ink);
            if(hintOn) paperLabel(entry.hint,hint,338,mid,mid-90,154,13,false,ink);
        }
    }
    opacity=1;base=original;rt->SetTransform(base);
}
}
