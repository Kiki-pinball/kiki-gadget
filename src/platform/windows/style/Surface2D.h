#pragma once

#include "SurfaceStyle.h"
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <map>
#include <string_view>

namespace kiki::native::ui_style {

// The host owns BeginDraw, EndDraw and the logical-to-device transform.
// A surface borrows the target for one frame, including a possible DXGI target.
class Surface2D {
public:
    Surface2D(ID2D1RenderTarget &target, IDWriteFactory &write);
    static D2D1_COLOR_F color(COLORREF ink);
    void clear(COLORREF ink);
    void background(float width, float height, const surface_style::Colors &colors);
    void box(float x, float y, float w, float h, COLORREF fill, float radius = 0,
             COLORREF edge = CLR_INVALID);
    void ellipse(float x, float y, float w, float h, COLORREF ink, float stroke = 0);
    void line(float x, float y, float x2, float y2, COLORREF ink, float width = 1.6f);
    void text(float x, float cy, std::wstring_view label, float size, COLORREF ink,
              bool bold = false, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
              float width = 4096, float minimumSize = 0);
    void action(float x, float y, float width, const wchar_t *label, COLORREF fill,
                COLORREF edge, COLORREF ink, bool active = false, float offset = 0,
                float height = surface_style::actionHeight);

private:
    ID2D1RenderTarget &target_;
    IDWriteFactory &write_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> round_;
    std::map<std::pair<float, bool>, Microsoft::WRL::ComPtr<IDWriteTextFormat>> fonts_;
};

// Adapter for buffered Win32 controls. Bind just the dirty rectangle and keep
// drawing coordinates relative to the entire client, even for partial repaints.
class DcRenderer {
public:
    bool ready();
    float textWidth(std::wstring_view label, float size, bool bold);
    template<class Paint>
    bool draw(HDC dc, const RECT &area, float sx, float sy, Paint paint) {
        if (!dc || area.right <= area.left || area.bottom <= area.top) return false;
        for (int attempt = 0; attempt < 2; ++attempt) {
            if (!ready() || FAILED(target_->BindDC(dc, &area))) return false;
            target_->BeginDraw();
            target_->SetTransform(D2D1::Matrix3x2F::Scale(sx, sy) *
                                  D2D1::Matrix3x2F::Translation(-area.left, -area.top));
            paint(*target_.Get(), *write_.Get());
            const auto result = target_->EndDraw();
            if (result != D2DERR_RECREATE_TARGET) return SUCCEEDED(result);
            target_.Reset();
        }
        return false;
    }
private:
    Microsoft::WRL::ComPtr<ID2D1Factory> factory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> write_;
    Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> target_;
};

}  // namespace kiki::native::ui_style
