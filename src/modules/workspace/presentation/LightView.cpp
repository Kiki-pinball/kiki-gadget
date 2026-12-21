#include "LightView.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace kiki::native::light_view {
namespace {
int component(const std::wstring &kind) {
    return kind == L"RGB_R" ? 0 : kind == L"RGB_G" ? 1 :
           kind == L"RGB_B" ? 2 : -1;
}
Gdiplus::Color color(const std::wstring &kind) {
    if (kind == L"RGB_R") return {255, 198, 40, 40};
    if (kind == L"RGB_G") return {255, 46, 125, 50};
    if (kind == L"RGB_B") return {255, 21, 101, 192};
    if (kind == L"RGB") return {255, 56, 189, 248};
    if (kind == L"FEATURE") return {255, 245, 245, 245};
    if (kind == L"MOTOR_DRIVE" || kind == L"MOTOR") return {255, 239, 108, 0};
    if (kind == L"GI") return {255, 251, 192, 45};
    if (kind == L"FLASHER") return {255, 255, 235, 59};
    if (kind == L"DIGITAL") return {255, 96, 125, 139};
    return {255, 230, 218, 238};
}
}

RECT fitImage(const RECT &available, Gdiplus::Image *image) {
    if (!image || image->GetLastStatus() != Gdiplus::Ok ||
        !image->GetWidth() || !image->GetHeight()) return available;
    const double width = std::max<LONG>(1, available.right - available.left);
    const double height = std::max<LONG>(1, available.bottom - available.top);
    const double ratio = std::min(width / image->GetWidth(),
                                  height / image->GetHeight());
    const LONG w = std::max<LONG>(1, static_cast<LONG>(image->GetWidth() * ratio));
    const LONG h = std::max<LONG>(1, static_cast<LONG>(image->GetHeight() * ratio));
    const LONG x = available.left + (static_cast<LONG>(width) - w) / 2;
    const LONG y = available.top + (static_cast<LONG>(height) - h) / 2;
    return {x, y, x + w, y + h};
}

void drawMarker(Gdiplus::Graphics &graphics, float x, float y, float radius,
                const Gdiplus::Color &base, bool active, bool chosen,
                double scale, int bloomPercent) {
    if (active) {
        const float spread = radius + static_cast<float>(
            8.0 * scale * std::clamp(bloomPercent, 0, 100) / 100.0);
        Gdiplus::GraphicsPath halo;
        halo.AddEllipse(x - spread, y - spread, spread * 2, spread * 2);
        Gdiplus::PathGradientBrush glow(&halo);
        glow.SetCenterColor(Gdiplus::Color(125, base.GetR(), base.GetG(), base.GetB()));
        Gdiplus::Color transparent(0, base.GetR(), base.GetG(), base.GetB());
        int count = 1;
        glow.SetSurroundColors(&transparent, &count);
        graphics.FillPath(&glow, &halo);
        Gdiplus::SolidBrush fill(Gdiplus::Color(225, base.GetR(), base.GetG(), base.GetB()));
        graphics.FillEllipse(&fill, x - radius, y - radius, radius * 2, radius * 2);
    }
    Gdiplus::Pen outline(active ? Gdiplus::Color(220, 35, 40, 43)
                                : Gdiplus::Color(100, 80, 95, 100),
                         static_cast<float>(scale));
    graphics.DrawEllipse(&outline, x - radius, y - radius, radius * 2, radius * 2);
    if (chosen) {
        Gdiplus::Pen selection(Gdiplus::Color(255, 30, 175, 180),
                               static_cast<float>(2 * scale));
        const float ring = radius + static_cast<float>(3 * scale);
        graphics.DrawEllipse(&selection, x - ring, y - ring, ring * 2, ring * 2);
    }
}

void paint(HDC device, const RECT &canvas, Gdiplus::Image *image,
           const std::vector<Lamp> &lamps, const Positions &positions,
           const std::wstring &selected, double scale, int bloomPercent,
           const Placements *placements) {
    Gdiplus::Graphics graphics(device);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    const int width = std::max<LONG>(1, canvas.right - canvas.left);
    const int height = std::max<LONG>(1, canvas.bottom - canvas.top);
    if (image)
        graphics.DrawImage(image, static_cast<INT>(canvas.left),
                           static_cast<INT>(canvas.top), width, height);
    for (size_t index = 0; index < lamps.size(); ++index) {
        const Lamp &lamp = lamps[index];
        if (lamp.id.empty() || !positions.count(lamp.id)) continue;
        const auto point = positions.at(lamp.id);
        auto base = color(lamp.kind);
        if (lamp.kind == L"RGB_PACKED" && std::isfinite(lamp.value)) {
            const auto rgb = static_cast<unsigned>(std::clamp(lamp.value, 0.0, 16777215.0));
            base = Gdiplus::Color(255, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
        }
        bool active = lamp.active;
        bool chosen = selected == lamp.id;
        bool combined = false;
        // Preserve the live view's existing layout-defined RGB membership.
        if (component(lamp.kind) >= 0 && positions.count(lamp.id)) {
            std::array<int, 3> rgb{};
            size_t first = lamps.size();
            int members = 0;
            for (size_t other = 0; other < lamps.size(); ++other) {
                const auto &candidate = lamps[other];
                const int channel = component(candidate.kind);
                if (channel < 0 || !positions.count(candidate.id)) continue;
                const auto at = positions.at(candidate.id);
                if (std::abs(at.x - point.x) > 0.000001 ||
                    std::abs(at.y - point.y) > 0.000001) continue;
                first = std::min(first, other);
                ++members;
                int level = static_cast<int>(std::clamp(candidate.value, 0.0, 255.0));
                if (!level && candidate.active) level = 255;
                rgb[channel] = std::max(rgb[channel], level);
                active = active || candidate.active || level != 0;
                chosen = chosen || selected == candidate.id;
            }
            if (members >= 2) {
                if (index != first) continue;
                combined = true;
                base = std::max({rgb[0], rgb[1], rgb[2]}) > 0
                    ? Gdiplus::Color(255, rgb[0], rgb[1], rgb[2]) : color(L"RGB");
            }
        }
        const float radius = static_cast<float>((combined ? 5.5 : 4.5) * scale);
        std::vector<game_library::playfield::Point> spots{point};
        if (placements) {
            const auto listed = placements->find(lamp.id);
            if (listed != placements->end())
                for (const auto &spot : listed->second)
                    if (std::abs(spot.x - point.x) > 0.000001 ||
                        std::abs(spot.y - point.y) > 0.000001)
                        spots.push_back(spot);
        }
        for (const auto &spot : spots) {
            const float x = static_cast<float>(canvas.left + spot.x * width);
            const float y = static_cast<float>(canvas.top + spot.y * height);
            drawMarker(graphics, x, y, radius, base, active, chosen, scale,
                       bloomPercent);
        }
    }
}

std::wstring hitTest(const RECT &canvas, const std::vector<Lamp> &lamps,
                     const Positions &positions, int x, int y, double scale) {
    double best = 20 * scale * 20 * scale;
    std::wstring selected;
    for (size_t index = 0; index < lamps.size(); ++index) {
        if (lamps[index].id.empty() || !positions.count(lamps[index].id)) continue;
        const auto point = positions.at(lamps[index].id);
        const double dx = x - (canvas.left + point.x * (canvas.right - canvas.left));
        const double dy = y - (canvas.top + point.y * (canvas.bottom - canvas.top));
        if (dx * dx + dy * dy < best) {
            best = dx * dx + dy * dy;
            selected = lamps[index].id;
        }
    }
    return selected;
}

}  // namespace kiki::native::light_view
