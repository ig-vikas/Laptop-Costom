#include "fan.h"
#include <wincodec.h>
#include <wincrypt.h>
#include <wrl/client.h>
#include <vector>

namespace lc::radial {
using Microsoft::WRL::ComPtr;
constexpr UINT edge=160, stride=edge*4, bytes=stride*edge;
using Pixels=std::vector<BYTE>;
static bool decode(const wchar_t* file,Pixels& data) {
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))) return false;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICStream> stream;
    if (file) {
        if (FAILED(factory->CreateDecoderFromFilename(file,nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder))) return false;
    } else {
        HRSRC resource=FindResourceW(nullptr,MAKEINTRESOURCEW(2),RT_RCDATA);
        if (!resource) return false;
        auto source=static_cast<BYTE*>(LockResource(LoadResource(nullptr,resource)));
        if (!source || FAILED(factory->CreateStream(&stream)) ||
            FAILED(stream->InitializeFromMemory(source,SizeofResource(nullptr,resource))) ||
            FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder))) return false;
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> converter;
    UINT w=0,h=0;
    if (FAILED(decoder->GetFrame(0,&frame)) || FAILED(frame->GetSize(&w,&h)) ||
        !w || !h || static_cast<UINT64>(w)*h>50000000) return false;
    const UINT maxSide=std::max(w,h);
    w=std::max(1u,static_cast<UINT>(static_cast<UINT64>(w)*edge/maxSide));
    h=std::max(1u,static_cast<UINT>(static_cast<UINT64>(h)*edge/maxSide));
    if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(frame.Get(),w,h,WICBitmapInterpolationModeFant)) ||
        FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(scaler.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,
                                    nullptr,0,WICBitmapPaletteTypeCustom))) return false;
    data.assign(bytes,0);
    UINT first=(edge-h)/2*stride+(edge-w)/2*4;
    return SUCCEEDED(converter->CopyPixels(nullptr,stride,bytes-first,data.data()+first));
}
bool iconFromFile(const wchar_t* file,std::wstring& encoded) {
    Pixels pixels;
    if (!decode(file,pixels)) return false;
    constexpr DWORD flags=CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF;
    DWORD size{};
    if (!CryptBinaryToStringW(pixels.data(),bytes,flags,nullptr,&size)) return false;
    std::wstring text(size,L'\0');
    if (!CryptBinaryToStringW(pixels.data(),bytes,flags,text.data(),&size)) return false;
    text.resize(size);
    encoded=std::move(text);
    return true;
}
static bool readIcon(const std::wstring& encoded,Pixels& result) {
    if (encoded.size()!=(bytes+2)/3*4) return false;
    result.resize(bytes);
    DWORD length=bytes;
    return CryptStringToBinaryW(encoded.c_str(),static_cast<DWORD>(encoded.size()),CRYPT_STRING_BASE64,
               result.data(),&length,nullptr,nullptr) && length==bytes;
}
bool validIcon(const std::wstring& value) {
    Pixels pixels;
    return value.empty() || readIcon(value,pixels);
}
bool Painter::imageBadge(const Palette& theme) {
    if (!image || cachedMark!=theme.mark || cachedImage!=theme.image) {
        release(image);
        Pixels pixels;
        if (theme.mark==2) {
            if (!readIcon(theme.image,pixels)) return false;
        } else if (!decode(nullptr,pixels)) return false;
        // Mask the corners once per decoded icon. The outer ring is drawn separately.
        for (UINT y=0;y<edge;++y) for (UINT x=0;x<edge;++x) {
            const float distance=std::hypot(x-79.5f,y-79.5f);
            const float m=std::clamp(80.f-distance,0.f,1.f);
            for (UINT c=0;c<4;++c) {
                auto& v=pixels[y*stride+x*4+c];
                v=static_cast<BYTE>(v*m);
            }
        }
        auto format=D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(rt->CreateBitmap({edge,edge},pixels.data(),stride,format,&image))) return false;
        cachedMark=theme.mark;
        cachedImage=theme.image;
    }
    rt->DrawBitmap(image,D2D1::RectF(-22,-22,22,22),1,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    return true;
}
}
