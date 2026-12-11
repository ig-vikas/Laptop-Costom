#include "fan.h"

namespace lc::radial {
using namespace D2D1;
Surface::~Surface() {
    reset();
    if (dc) DeleteDC(dc);
}
void Surface::reset() {
    if (original) SelectObject(dc,original);
    if (bitmap) DeleteObject(bitmap);
    bitmap = nullptr;
    original = nullptr;
    size = {};
    origin = {};
}

bool Surface::resize(float scale, float right, float top) {
    const auto pixels = [scale](float dip) { return static_cast<LONG>(std::ceil(dip*scale)); };
    const POINT center{pixels(margin),pixels(top)};
    const SIZE extent{center.x+pixels(right),center.y+pixels(margin)};
    if (bitmap && size.cx == extent.cx && size.cy == extent.cy) return true;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = extent.cx;
    info.bmiHeader.biHeight = -extent.cy;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* pixelsOut{};
    HBITMAP next = CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixelsOut,nullptr,0);
    if (!next) return false;
    HGDIOBJ old = SelectObject(dc,next);
    if (!old || old == HGDI_ERROR) { DeleteObject(next); return false; }
    if (!original) original = old;
    if (bitmap) DeleteObject(bitmap);
    bitmap = next;
    origin = center;
    size = extent;
    return true;
}

bool Surface::present(HWND window, POINT anchor) const {
    POINT position{anchor.x-origin.x,anchor.y-origin.y}, zero{};
    SIZE extent = size;
    BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    return UpdateLayeredWindow(window,nullptr,&position,&extent,dc,&zero,0,&blend,ULW_ALPHA) != FALSE;
}

void Surface::print(HDC dest) const {
    BitBlt(dest,0,0,size.cx,size.cy,dc,0,0,SRCCOPY);
}

Painter::~Painter() { release(landscape); release(image); for (auto& face : faces) release(face); }
bool Painter::init(bool badgeOnly) {
    if (!initializeGraphics(true,!badgeOnly)) return false;
    if (badgeOnly) return true;
    constexpr float sizes[]{17.f,17.f,16.f,12.5f};
    for (int i=0; i<faceCount; ++i) {
        const auto family = i==glyph ? L"Segoe MDL2 Assets" : profile.theme && i!=hint ? L"Segoe Print" : L"Segoe UI";
        const bool display=i==heading || i==label;
        const auto weight = display ? (profile.theme?DWRITE_FONT_WEIGHT_BOLD:DWRITE_FONT_WEIGHT_SEMI_BOLD) : DWRITE_FONT_WEIGHT_NORMAL;
        if (FAILED(fonts->CreateTextFormat(family,nullptr,weight,DWRITE_FONT_STYLE_NORMAL,
                        DWRITE_FONT_STRETCH_NORMAL,sizes[i],L"en-US",&faces[i]))) return false;
        faces[i]->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        faces[i]->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        faces[i]->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    return true;
}
void Painter::color(UINT rgb, float alpha) {
    brush->SetColor(ColorF(rgb,alpha*opacity));
}
void Painter::circle(float x, float y, float radius, UINT rgb, float width) {
    color(rgb);
    auto shape = Ellipse(Point2F(x,y),radius,radius);
    if (width > 0) rt->DrawEllipse(shape,brush,width);
    else rt->FillEllipse(shape,brush);
}

void Painter::sector(float r1, float r2, float a, float b, UINT fill, UINT stroke,
                     float border, float alpha, bool painted) {
    ID2D1PathGeometry* shape{};
    ID2D1GeometrySink* sink{};
    if (FAILED(factory->CreatePathGeometry(&shape))) return;
    if (SUCCEEDED(shape->Open(&sink))) {
        auto at = [](float radius, float degrees) {
            auto p = polar(radius,degrees);
            return Point2F(p.x,p.y);
        };
        sink->BeginFigure(at(r1,a),D2D1_FIGURE_BEGIN_FILLED);
        if (painted) {
            // Each leaf meets a raised fold. Three straight edges give the fan its paper silhouette.
            sink->AddLine(at(r2-2,a));
            sink->AddLine(at(r2,(a+b)*.5f));
            sink->AddLine(at(r2-2,b));
        } else {
            sink->AddLine(at(r2,a));
            sink->AddArc(ArcSegment(at(r2,b),SizeF(r2,r2),0,D2D1_SWEEP_DIRECTION_CLOCKWISE,D2D1_ARC_SIZE_SMALL));
        }
        sink->AddLine(at(r1,b));
        sink->AddArc(ArcSegment(at(r1,a),SizeF(r1,r1),0,D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,D2D1_ARC_SIZE_SMALL));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        if (SUCCEEDED(sink->Close())) {
            // Lift the outside edge of a selected wedge without a blur pass.
            ID2D1LinearGradientBrush* light{};
            if (!profile.theme && stroke && border>1.f) {
                const D2D1_GRADIENT_STOP stops[] = {
                    {0,ColorF(mix(profile.colors().background,fill,18),opacity)},
                    {.62f,ColorF(mix(profile.colors().background,fill,profile.theme ? 55:93),opacity)},
                    {1,ColorF(profile.colors().accent,opacity)}
                };
                ID2D1GradientStopCollection* colors{};
                if (SUCCEEDED(rt->CreateGradientStopCollection(stops,3,&colors))) {
                    const auto mid = (a+b)*.5f;
                    rt->CreateLinearGradientBrush(LinearGradientBrushProperties(at(r1,mid),at(r2,mid)),
                                                  colors,&light);
                    release(colors);
                }
            }
            if (painted && landscape) {
                landscape->SetOpacity(opacity);
                rt->FillGeometry(shape,landscape);
            } else if (light) {
                rt->FillGeometry(shape,light);
                release(light);
            } else {
                color(fill,alpha);
                rt->FillGeometry(shape,brush);
            }
            if (stroke) {
                color(stroke,alpha);
                rt->DrawGeometry(shape,brush,border);
            }
        }
        release(sink);
    }
    release(shape);
}

void Painter::text(const wchar_t* name, Face face, float x, float y, float width, float tilt, UINT rgb) {
    color(rgb);
    // Form the rotation directly so the graphics DLLs can be unloaded when idle.
    const float c = std::cos(tilt*radians), s = std::sin(tilt*radians);
    float factor=(face==glyph ? profile.icons : profile.font)/100.f;
    if (face==glyph) factor*=std::min(1.f,5.5f/profile.count());
    if (face!=glyph) {
        IDWriteTextLayout* layout{};
        if (SUCCEEDED(fonts->CreateTextLayout(name,lstrlenW(name),faces[face],1000,80,&layout))) {
            DWRITE_TEXT_METRICS metric{};
            layout->GetMetrics(&metric);
            if (metric.width>0) factor=std::min(factor,width/metric.width);
            layout->Release();
        }
    }
    rt->SetTransform(Matrix3x2F(c*factor,s*factor,-s*factor,c*factor,x,y)*base);
    rt->DrawText(name,static_cast<UINT32>(lstrlenW(name)),faces[face],
                 RectF(-500,-16,500,16),brush,D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
    rt->SetTransform(base);
}

void Painter::badge(bool lit) {
    const auto& t=profile.colors();
    rt->SetTransform(Matrix3x2F::Scale(profile.center/52.f,profile.center/52.f)*base);
    if (profile.theme==1 && t.mark==1) {
        color(t.panel,.008f);rt->FillEllipse(Ellipse({0,0},26,26),brush);
    } else {
    for (int i=4;i>=1;--i) {
        opacity=profile.glow/100.f*(lit?.24f:.11f)*(5-i);
        circle(0,0,25.f+i,t.accent,1.2f);
    }
    opacity=1;
    circle(0,0,26,t.background);
    if (profile.border>0) circle(0,0,25,lit?t.text:t.light,profile.border/10.f);
    circle(0,0,22.6f,t.accent,1);
    }
    if (t.mark==1) {
        // Each silhouette uses cubic curves to keep the sloping brim crisp at small sizes.

        const float tilt=-11*radians;
        rt->SetTransform(Matrix3x2F(std::cos(tilt),std::sin(tilt),-std::sin(tilt),std::cos(tilt),0,0)*
                         Matrix3x2F::Scale(profile.center/43.f,profile.center/43.f)*base);
        auto ink=[&](D2D1_POINT_2F start,std::initializer_list<D2D1_BEZIER_SEGMENT> curves,unsigned fill,float outline) {
            ID2D1PathGeometry* shape{};ID2D1GeometrySink* pen{};
            if(FAILED(factory->CreatePathGeometry(&shape))) return;
            if(SUCCEEDED(shape->Open(&pen))) {
                pen->BeginFigure(start,D2D1_FIGURE_BEGIN_FILLED);
                for(const auto& segment:curves) pen->AddBezier(segment);
                pen->EndFigure(D2D1_FIGURE_END_CLOSED);
                if(SUCCEEDED(pen->Close())) {
                    color(fill);rt->FillGeometry(shape,brush);
                    if(outline>0) {color(profile.theme?t.text:t.background);rt->DrawGeometry(shape,brush,outline);}
                }
                release(pen);
            }
            release(shape);
        };
        ink({-19,4},{{{-16,0},{-8,0},{0,1}},{{9,0},{16,0},{19,2}},{{22,6},{9,11},{0,10}},{{-10,11},{-19,9},{-19,4}}},t.light,1.25f);
        ink({-18,6},{{{-3,11},{10,6},{19,3}},{{17,8},{3,11},{-6,10}},{{-12,10},{-17,8},{-18,6}}},mix(t.light,t.accent,32),0);
        ink({-11,3},{{{-10,-6},{-9,-12},{-2,-13}},{{7,-15},{12,-7},{12,2}},{{6,7},{-4,7},{-11,3}}},t.light,1.2f);
        ink({3,-12},{{{10,-10},{12,-4},{11,2}},{{9,4},{7,4},{4,5}},{{8,-1},{8,-8},{3,-12}}},mix(t.light,t.accent,28),0);
        ink({-10.8f,-.6f},{{{-6,2},{4,3},{11.7f,-2}},{{12,-1},{12,1},{12,2.5f}},{{6,7},{-3,7},{-11,3}},{{-11,1},{-11,0},{-10.8f,-.6f}}},t.accent,.75f);
        color(profile.theme?t.panel:t.text);rt->DrawLine({-6,-6},{-3,-9},brush,1.35f);
        color(t.active);rt->DrawLine({-7,1.7f},{-2,2.8f},brush,1.2f);
        color(mix(t.edge,t.light,55));for(int i=0;i<3;++i) rt->DrawLine({-14.f+3*i,5.4f+i*.4f},{-12.5f+3*i,6.1f+i*.4f},brush,.7f);
    } else if (t.mark==3 || !imageBadge(t)) {
        for (int i=0;i<4;++i) sector(5,18,45.f+i*90-20,45.f+i*90+20,i%2?t.light:t.accent);
        circle(0,0,3,t.text);
    }
    rt->SetTransform(base);
}

void Painter::fan(const Frame& frame) {
    const auto center = base;
    const auto& categories=profile.menu;
    const auto& t=profile.colors();
    const auto quiet=mix(t.panel,t.text,76);
    const float categoryAngle=profile.angle();
    const float gap=profile.spacing*.075f;
    const float alpha=profile.opacity/100.f;
    // Keep the short gaps traversable, without making the whole square intercept clicks.
    sector(profile.center*.5f-1,divider,0,90,t.background,0,1,.009f);
    if (frame.category >= 0) {
        const float first = start(frame.category,profile);
        sector(divider-1,outer,first,first+spread,t.background,0,1,.009f);
    }
    opacity = alpha*frame.open;
    const float grow = .77f + .23f*frame.open;
    base = Matrix3x2F::Scale(grow,grow)*center;
    rt->SetTransform(base);
    sector(inner-1,divider+1,0,90,t.background,t.edge);
    for (int i=0;i<profile.count();++i) {
        float a = i*categoryAngle, b = a+categoryAngle, mid = a+categoryAngle*.5f;
        bool active = i==frame.category;
        const auto accent=categories[i].accent ? categories[i].accent : t.light;
        sector(inner,divider,a+gap,b-gap,active ? (categories[i].accent?mix(t.background,accent,35):profile.theme?t.accent:t.active) : t.panel,
               active ? (profile.theme?t.active:accent) : t.edge,active ? 1.35f : .85f);
        if(profile.theme && !active) {
            // A crosshatched shadow under the icon leaves the lettering on flat ink.
            sector(inner+2,inner+27,a+.65f,b-.65f,mix(t.panel,t.accent,20));
            for(int line=0;line<4;++line) {
                const float pos=a+(line+1)*categoryAngle/5.5f;
                auto lo=polar(inner+4,pos),hi=polar(inner+20,pos+categoryAngle*.10f);
                color(t.edge);rt->DrawLine({lo.x,lo.y},{hi.x,hi.y},brush,1.3f);
            }
        }
        if (active) {
            sector(inner+2,inner+8,a+1,b-1,accent);
            sector(divider-4,divider,a+(profile.theme?1.7f:.35f),b-(profile.theme?1.7f:.35f),accent);
        }
        if (profile.theme) {
            // Short ink strokes along the leading edge give each panel a hand-drawn accent.
            for(int n=0;n<4;++n) {
                auto tip=polar(divider-14-n*3.f,a+1.4f+n*.65f);
                auto tail=polar(divider-39+n*2.f,a+1.2f+n*.65f);
                color(active?t.active:t.edge);rt->DrawLine({tip.x,tip.y},{tail.x,tail.y},brush,n==0?2.f:1.f);
            }
            for (int tick=1;tick<7;++tick) {
                float angle=a+tick*categoryAngle/7;
                sector(divider-(tick%3?6:9),divider-3,angle-.12f,angle+.12f,
                       active?t.light:mix(t.edge,t.light,35));
            }
        }
        const Point icon = polar(102,mid), name = polar(165,mid);
        text(categories[i].symbol.c_str(),glyph,icon.x,icon.y,35,0,active ? t.text : (categories[i].accent?accent:profile.theme?t.light:t.muted));
        const bool flat=profile.upright && mid>50;
        text(categories[i].label.c_str(),heading,name.x,name.y,flat?std::min(95.f,categoryAngle*4.f):99.f,
             flat?0:mid-90,active?t.text:mix(t.text,quiet,22));
        const auto marker = polar(216,mid);
        circle(marker.x,marker.y,active ? 2.8f : 1.7f,active ? accent : t.muted);
    }
    if (frame.category>=0 && frame.submenu>0) {
        int group = frame.category;
        const float first = start(group,profile), angle = pitch(group,profile);
        const float reveal = grow*(.92f+.08f*frame.submenu);
        // Expand from the first ring's rim without covering any primary labels.
        base = Matrix3x2F::Scale(reveal,reveal)*center;
        rt->SetTransform(base);
        opacity = alpha*frame.open*frame.submenu;
        const float inside = secondary*grow/reveal;
        sector(inside,outer,first,first+spread,t.background,t.edge);
        for (int i=0;i<categories[group].count();++i) {
            const bool active = i==frame.item;
            const auto& entry = categories[group].items[i];
            const float a = first+i*angle, mid = a+angle*.5f;
            const unsigned accent=entry.accent?entry.accent:t.light;
            sector(inside+1,outer-1,a+gap,a+angle-gap,active ? (entry.accent?mix(t.background,accent,45):t.active) : t.panel,
                   active ? accent : t.edge,active ? 1.45f : .9f);
            if(profile.theme) {
                // Two offset cuts and printed dots sit outside the command's text area.
                sector(inside+2,inside+7,a+.5f,a+angle-.5f,active?t.light:t.accent);
                for(int row=0;row<3;++row) for(int col=0;col<4;++col) {
                    auto dot=polar(outer-12-row*5.f,a+angle*(.14f+.15f*col+.05f*(row%2)));
                    circle(dot.x,dot.y,1.35f-row*.34f,active?t.edge:mix(t.panel,t.edge,70));
                }
            }
            if (active) sector(outer-5,outer-1,a+(profile.theme?angle*.12f:.22f),a+angle-(profile.theme?angle*.12f:.22f),accent);
            if(deviceWedge(entry,frame,mid,active)) continue;
            const Point name = polar((inside+outer)*.5f,mid);
            const Point shift = polar(1,mid+90);
            const bool hasHint=profile.hints && !entry.hint.empty();
            const float offset=hasHint?-9.f:0.f;
            if (!entry.symbol.empty()) {
                auto pos=polar(inside+22,mid);
                text(entry.symbol.c_str(),glyph,pos.x,pos.y,26,0,accent);
            }
            text(entry.label.c_str(),label,name.x+offset*shift.x,name.y+offset*shift.y,entry.symbol.empty()?178.f:123.f,
                 mid-90,active ? t.text : (entry.accent?accent:t.text));
            if (hasHint)
                text(entry.hint.c_str(),hint,name.x+11*shift.x,name.y+11*shift.y,182,
                     mid-90,active ? t.text : quiet);
        }
    }
    opacity = 1;
    base = center;
    rt->SetTransform(base);
}

bool Painter::draw(Surface& dest, float scale, const Frame& frame) {
    const RECT area{0,0,dest.size.cx,dest.size.cy};
    if (!target() || FAILED(rt->BindDC(dest.dc,&area))) return false;
    rt->BeginDraw();
    rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    rt->Clear(ColorF(0,0.f));
    base = Matrix3x2F(scale,0,0,scale,static_cast<float>(dest.origin.x),static_cast<float>(dest.origin.y));
    rt->SetTransform(base);
    if (frame.open>0) {
        if(profile.theme==1) {if(!prepareLandscape()) {rt->EndDraw();return false;} coastalFan(frame);} else fan(frame);
    }
    badge(frame.open>0);
    if (frame.feedback) {
        color(profile.colors().panel);
        auto notice = RoundedRect(RectF(36,-22,264,22),12,12);
        rt->FillRoundedRectangle(notice,brush);
        color(profile.colors().accent);
        rt->DrawRoundedRectangle(notice,brush,1);
        text(L"Preview",hint,76,0,75,0,profile.colors().light);
        text(frame.feedback,label,183,0,155,0,profile.colors().text);
    }
    if (SUCCEEDED(rt->EndDraw())) return true;
    release(landscape); release(image); release(brush); release(rt);
    return false;
}
}
