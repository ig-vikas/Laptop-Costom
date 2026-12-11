#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

namespace lc {
template<class T> void release(T*& item) {
    if (item) item->Release();
    item = nullptr;
}

struct Graphics {
    // The tray and the collapsed icon need neither of these factories.
    HMODULE drawing = LoadLibraryExW(L"d2d1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE writing{};
    ID2D1Factory* factory{};
    IDWriteFactory* fonts{};
    ID2D1DCRenderTarget* rt{};
    ID2D1SolidColorBrush* brush{};
    bool transparent = false;

    Graphics() = default;
    Graphics(const Graphics&) = delete;
    Graphics& operator=(const Graphics&) = delete;
    ~Graphics() {
        release(brush); release(rt); release(fonts); release(factory);
        if (drawing) FreeLibrary(drawing);
        if (writing) FreeLibrary(writing);
    }

    // A slightly tapered piece of paper with two clipped corners and an ink outline.
    void paper(D2D1_RECT_F box,UINT fill,UINT outline,float weight,float alpha=1) {
        const float x=box.left,y=box.top,w=box.right-x,h=box.bottom-y;
        const float bevel=(w<26 || h<20)?1.5f:3.2f;
        const D2D1_POINT_2F corners[]={{x+bevel,y+1},{x+w-1,y},{x+w,y+h-bevel},{x+w-bevel,y+h},{x+1,y+h-.7f},{x,y+bevel}};
        ID2D1PathGeometry* path{};ID2D1GeometrySink* sink{};
        if(FAILED(factory->CreatePathGeometry(&path))) return;
        if(SUCCEEDED(path->Open(&sink))) {
            sink->BeginFigure(corners[0],D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLines(corners+1,5);sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if(SUCCEEDED(sink->Close())) {
                brush->SetColor(D2D1::ColorF(fill,alpha));rt->FillGeometry(path,brush);
                if(weight>0) {brush->SetColor(D2D1::ColorF(outline,alpha));rt->DrawGeometry(path,brush,weight);}
            }
            release(sink);
        }
        release(path);
    }
    bool target() {
        if (rt && brush) return true;
        release(brush);
        release(rt);
        auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, transparent ? D2D1_ALPHA_MODE_PREMULTIPLIED : D2D1_ALPHA_MODE_IGNORE), 96, 96);
        return SUCCEEDED(factory->CreateDCRenderTarget(&properties, &rt)) &&
               SUCCEEDED(rt->CreateSolidColorBrush(D2D1::ColorF(0), &brush));
    }
    bool initializeGraphics(bool alpha = false,bool textNeeded = true) {
        transparent = alpha;
        if (textNeeded) writing=LoadLibraryExW(L"dwrite.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!drawing || (textNeeded && !writing)) return false;
        using MakeFactory = HRESULT(WINAPI*)(D2D1_FACTORY_TYPE, REFIID, const D2D1_FACTORY_OPTIONS*, void**);
        const auto makeDrawing = reinterpret_cast<MakeFactory>(
            reinterpret_cast<void*>(GetProcAddress(drawing, "D2D1CreateFactory")));
        const auto makeWriting = reinterpret_cast<decltype(&DWriteCreateFactory)>(
            writing?reinterpret_cast<void*>(GetProcAddress(writing, "DWriteCreateFactory")):nullptr);
        if (!makeDrawing || (textNeeded && !makeWriting) ||
            FAILED(makeDrawing(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory),
                               nullptr, reinterpret_cast<void**>(&factory))) ||
            (textNeeded && FAILED(makeWriting(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
                               reinterpret_cast<IUnknown**>(&fonts)))) || !target()) return false;
        return true;
    }
};
}
