#pragma once

#include <windows.h>
#include <d2d1.h>
#include <wrl/client.h>
#include <initguid.h>
#include <wincodec.h>

namespace kiki::gadget_app {

inline constexpr int headerIconSize = 40;
inline constexpr float headerIconRadius = headerIconSize / 2.0f;
inline constexpr D2D1_POINT_2F headerIconCenter{38, 35};

// Use the same multi-resolution icon as the main window. The brush belongs
// to this render target, which the shell recreates when the monitor DPI changes.
inline Microsoft::WRL::ComPtr<ID2D1BitmapBrush> launchpadIcon(
    ID2D1RenderTarget &target, HINSTANCE instance, int pixels) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory)))) return {};
    const auto icon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(101),
                                                   IMAGE_ICON, pixels, pixels, 0));
    if (!icon) return {};
    ComPtr<IWICBitmap> image;
    const HRESULT result = factory->CreateBitmapFromHICON(icon, &image);
    DestroyIcon(icon);
    if (FAILED(result)) return {};

    ComPtr<IWICFormatConverter> converter;
    ComPtr<ID2D1Bitmap> bitmap;
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(image.Get(), GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(target.CreateBitmapFromWicBitmap(converter.Get(), &bitmap))) return {};
    ComPtr<ID2D1BitmapBrush> brush;
    if (FAILED(target.CreateBitmapBrush(bitmap.Get(), &brush))) return {};
    const auto size = bitmap->GetSize();
    brush->SetTransform(D2D1::Matrix3x2F::Scale(headerIconSize / size.width, headerIconSize / size.height) *
                        D2D1::Matrix3x2F::Translation(headerIconCenter.x - headerIconRadius,
                                                      headerIconCenter.y - headerIconRadius));
    return brush;
}

inline void drawLaunchpadIcon(ID2D1RenderTarget &target, ID2D1BitmapBrush &brush) {
    // The icon's alpha preserves the rim, including the raised shoulders.
    target.FillRectangle(D2D1::RectF(headerIconCenter.x - headerIconRadius, headerIconCenter.y - headerIconRadius,
                                   headerIconCenter.x + headerIconRadius, headerIconCenter.y + headerIconRadius), &brush);
}

}  // namespace kiki::gadget_app
