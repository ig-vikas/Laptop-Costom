#pragma once
#include "graphics.h"
#include "device.h"
#include "radial.h"

namespace lc::radial {
bool iconFromFile(const wchar_t* file,std::wstring& encoded);
bool validIcon(const std::wstring& encoded);
// The small icon is kept as a premultiplied bitmap. Large surfaces and text
// resources are released as soon as the animated fan collapses.
struct Surface {
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap{};
    HGDIOBJ original{};
    SIZE size{};
    POINT origin{};
    Surface() = default;
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
    ~Surface();
    void reset();
    bool resize(float scale, float right, float top);
    bool present(HWND window, POINT anchor) const;
    void print(HDC dest) const;
};

struct Frame {
    int category = -1, item = -1;
    float open = 0, submenu = 0;
    const wchar_t* feedback = nullptr;
    device::Values devices=device::example();
};

class Painter : private Graphics {
    const Profile& profile;
    ID2D1Bitmap* image{};
    ID2D1BitmapBrush* landscape{};
    bool prepareLandscape();
    void coastalFan(const Frame&);
    int cachedMark=-1;
    std::wstring cachedImage;
    bool imageBadge(const Palette& theme);
    enum Face { heading, glyph, label, hint, faceCount };
    IDWriteTextFormat* faces[faceCount]{};
    D2D1::Matrix3x2F base{};
    float opacity = 1;
    void color(UINT rgb, float alpha = 1);
    void circle(float x, float y, float radius, UINT rgb, float width = 0);
    void sector(float r1, float r2, float a, float b, UINT fill, UINT stroke = 0,
                float border = 1, float alpha = 1,bool painted=false);
    void text(const wchar_t* name, Face face, float x, float y, float width, float tilt, UINT rgb);
    void paperLabel(const std::wstring&,Face,float,float,float,float,float,bool,unsigned);
    void badge(bool lit);
    void fan(const Frame& frame);
    bool deviceWedge(const Entry&,const Frame&,float angle,bool active);
public:
    explicit Painter(const Profile& options=standard):profile(options) {}
    ~Painter();
    bool init(bool badgeOnly=false);
    bool draw(Surface& dest, float scale, const Frame& frame);
};
}
