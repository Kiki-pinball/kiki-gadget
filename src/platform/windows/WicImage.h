#pragma once

#include <windows.h>
#include <initguid.h>
#include <wincodec.h>
#include <cstdint>
#include <string>
#include <vector>
#include <utility>

namespace kiki::native::wic_image {
template<class T> struct Pointer {
    T *value = nullptr;
    ~Pointer() { if (value) value->Release(); }
    T *operator->() const { return value; }
};
struct Image {
    UINT width = 0, height = 0;
    std::vector<BYTE> pixels;
};

// WIC supplies WebP decoding when the Windows WebP codec is installed.
// Bound decoded pixels before allocation, including for compressed images.
inline bool decode(const std::wstring &path, Image *image, BYTE *data = nullptr, DWORD size = 0) {
    struct Apartment {
        HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
    } apartment;
    Pointer<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_IWICImagingFactory, reinterpret_cast<void **>(&factory.value)))) return false;
    Pointer<IWICStream> stream;
    Pointer<IWICBitmapDecoder> decoder;
    if (data) {
        if (FAILED(factory->CreateStream(&stream.value)) ||
            FAILED(stream->InitializeFromMemory(data, size)) ||
            FAILED(factory->CreateDecoderFromStream(stream.value, nullptr,
                WICDecodeMetadataCacheOnDemand, &decoder.value))) return false;
    } else if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
        WICDecodeMetadataCacheOnDemand, &decoder.value))) return false;
    Pointer<IWICBitmapFrameDecode> frame;
    UINT width = 0, height = 0;
    if (FAILED(decoder->GetFrame(0, &frame.value)) || FAILED(frame->GetSize(&width, &height)) ||
        !width || !height || static_cast<std::uint64_t>(width) * height > 16 * 1024 * 1024)
        return false;
    Pointer<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(&converter.value)) ||
        FAILED(converter->Initialize(frame.value, GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
    Image decoded;
    decoded.width = width;
    decoded.height = height;
    decoded.pixels.resize(static_cast<size_t>(width) * height * 4);
    if (FAILED(converter->CopyPixels(nullptr, width * 4,
        static_cast<UINT>(decoded.pixels.size()), decoded.pixels.data()))) return false;
    *image = std::move(decoded);
    return true;
}
} // namespace kiki::native::wic_image
