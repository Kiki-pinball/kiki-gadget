#define UNICODE
#define NOMINMAX
#include "Surface2D.h"

namespace kiki::native::ui_style {
using Microsoft::WRL::ComPtr;

bool DcRenderer::ready() {
    if (!factory_ && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                              factory_.GetAddressOf()))) return false;
    if (!write_ && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown **>(write_.GetAddressOf())))) return false;
    if (target_) return true;
    const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
    return SUCCEEDED(factory_->CreateDCRenderTarget(&properties, target_.GetAddressOf()));
}

static HRESULT createFormat(IDWriteFactory &write, float size, bool bold, IDWriteTextFormat **out) {
    return write.CreateTextFormat(font::bodyFace, nullptr,
        bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", out);
}

static float measureWidth(IDWriteFactory &write, IDWriteTextFormat *format, std::wstring_view label) {
    ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(write.CreateTextLayout(label.data(), static_cast<UINT32>(label.size()),
            format, 16384, format->GetFontSize()*2, &layout)) ||
        FAILED(layout->GetMetrics(&metrics))) return 0;
    return metrics.width;
}

float DcRenderer::textWidth(std::wstring_view label, float size, bool bold) {
    ComPtr<IDWriteTextFormat> format;
    if (!ready() || FAILED(createFormat(*write_.Get(), size, bold, &format))) return 0;
    return measureWidth(*write_.Get(), format.Get(), label);
}

Surface2D::Surface2D(ID2D1RenderTarget &target, IDWriteFactory &write)
    : target_(target), write_(write) {
    target_.CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), &brush_);
    ComPtr<ID2D1Factory> factory;
    target_.GetFactory(&factory);
    const auto stroke = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND);
    factory->CreateStrokeStyle(stroke, nullptr, 0, &round_);
}

D2D1_COLOR_F Surface2D::color(COLORREF ink) {
    return D2D1::ColorF(GetRValue(ink) / 255.f, GetGValue(ink) / 255.f, GetBValue(ink) / 255.f);
}

void Surface2D::clear(COLORREF ink) { target_.Clear(color(ink)); }

void Surface2D::background(float width, float height, const surface_style::Colors &colors) {
    const D2D1_GRADIENT_STOP stops[] = {{0, color(colors.top)}, {1, color(colors.bottom)}};
    ComPtr<ID2D1GradientStopCollection> collection;
    ComPtr<ID2D1LinearGradientBrush> gradient;
    if (FAILED(target_.CreateGradientStopCollection(stops, 2, &collection)) ||
        FAILED(target_.CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(), D2D1::Point2F(0, height)), collection.Get(), &gradient))) {
        clear(colors.top);
        return;
    }
    target_.FillRectangle(D2D1::RectF(0, 0, width, height), gradient.Get());
}

void Surface2D::box(float x, float y, float w, float h, COLORREF fill, float radius, COLORREF edge) {
    if (!brush_ || w <= 0 || h <= 0) return;
    const auto rect = D2D1::RoundedRect(D2D1::RectF(x, y, x+w, y+h), radius, radius);
    brush_->SetColor(color(fill));
    target_.FillRoundedRectangle(rect, brush_.Get());
    if (edge != CLR_INVALID) {
        brush_->SetColor(color(edge));
        target_.DrawRoundedRectangle(rect, brush_.Get());
    }
}

void Surface2D::ellipse(float x, float y, float w, float h, COLORREF ink, float stroke) {
    if (!brush_) return;
    const auto shape = D2D1::Ellipse(D2D1::Point2F(x+w/2, y+h/2), w/2, h/2);
    brush_->SetColor(color(ink));
    if (stroke > 0) target_.DrawEllipse(shape, brush_.Get(), stroke);
    else target_.FillEllipse(shape, brush_.Get());
}

void Surface2D::line(float x, float y, float x2, float y2, COLORREF ink, float width) {
    if (!brush_) return;
    brush_->SetColor(color(ink));
    target_.DrawLine(D2D1::Point2F(x,y), D2D1::Point2F(x2,y2), brush_.Get(), width, round_.Get());
}

void Surface2D::text(float x, float cy, std::wstring_view label, float size, COLORREF ink,
                     bool bold, DWRITE_TEXT_ALIGNMENT align, float width, float minimumSize) {
    if (!brush_ || label.empty() || width <= 0) return;
    auto &format = fonts_[{size, bold}];
    if (!format) {
        if (FAILED(createFormat(write_, size, bold, &format))) return;
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        ComPtr<IDWriteInlineObject> ellipsis;
        if (SUCCEEDED(write_.CreateEllipsisTrimmingSign(format.Get(), &ellipsis))) {
            const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            format->SetTrimming(&trim, ellipsis.Get());
        }
    }
    format->SetTextAlignment(align);
    if (minimumSize > 0 && size > minimumSize) {
        const float measured = measureWidth(write_, format.Get(), label);
        if (measured > width) {
            text(x, cy, label, std::max(minimumSize, size * width / measured),
                 ink, bold, align, width);
            return;
        }
    }
    const float left = x - (align == DWRITE_TEXT_ALIGNMENT_CENTER ? width/2 :
                            align == DWRITE_TEXT_ALIGNMENT_TRAILING ? width : 0);
    brush_->SetColor(color(ink));
    target_.DrawTextW(label.data(), static_cast<UINT32>(label.size()), format.Get(),
        D2D1::RectF(left, cy-size, left+width, cy+size), brush_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Surface2D::action(float x, float y, float width, const wchar_t *label, COLORREF fill,
                       COLORREF edge, COLORREF ink, bool active, float offset, float height) {
    box(x, y, width, height, surface_style::actionFill(fill, ink, active),
        surface_style::actionCorner, edge);
    text(x + width/2 + offset, y + height/2, label, surface_style::value, ink, true, DWRITE_TEXT_ALIGNMENT_CENTER,
         width - 2*offset - 8);
}
}  // namespace kiki::native::ui_style
