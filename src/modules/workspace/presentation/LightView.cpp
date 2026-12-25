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

namespace {
// Hit testing and painting use the same schematic. Ring pixels start at
// six o'clock. Cabinet order runs down the left rail and up the right.
struct PanelGeometry {
    float x, y, width, height, radius;
    bool rails;

    PanelGeometry(const RECT &r, const expression::Panel &panel)
        : x(float(r.left)), y(float(r.top)), width(float(r.right-r.left)),
          height(float(r.bottom-r.top)), rails(panel.hasRails()) {
        radius = std::min(width * (rails ? .126f : .181f), height * .235f);
    }
    float center(int side) const {
        return x + width * (.5f + (side ? 1.f : -1.f) * (rails ? .17f : .225f));
    }
    float ringY() const { return y + height * .46f; }
    float railX(bool right, bool outer) const {
        const float edge = outer ? .046f : .102f;
        return x + width * (right ? 1.f-edge : edge);
    }
    template<class Draw> void pixels(const expression::Panel &panel, Draw draw) const {
        const int n = panel.ringSize();
        for (int i = 0; i < 2*n; ++i) {
            const double a = (i % n) * 6.283185307179586 / n;
            draw(i, center(i/n) - radius*float(std::sin(a)),
                 ringY() + radius*float(std::cos(a)), radius * .09f);
        }
        if (!rails) return;
        for (int i = 0; i < (panel.direct ? 144 : 96); ++i) {
            const bool outer = i >= 96;
            const bool right = outer ? i >= 120 : i >= 48;
            const int count = outer ? 24 : 48;
            const int index = right && !outer ? 95-i : i % count;
            const float step = height * .82f / count;
            draw(46+i, railX(right, outer), y + .09f*height + (index+.5f)*step, step*.39f);
        }
    }
};
}

int expressionHit(const RECT &canvas, const expression::Panel &panel, int x, int y) {
    float nearest = 1e9f;
    int pixel = -1;
    PanelGeometry(canvas, panel).pixels(panel, [&](int id, float px, float py, float radius) {
        const float distance = (px-x)*(px-x) + (py-y)*(py-y);
        const float reach = std::max(radius*1.7f, 8.f);
        if (distance < nearest && distance <= reach*reach) {
            pixel = id;
            nearest = distance;
        }
    });
    return pixel;
}

void paintExpression(HDC device, const RECT &canvas, const expression::Panel &panel,
                     const expression::Frame &frame, int selected, double scale, int bloomPercent,
                     COLORREF text, COLORREF muted) {
    PanelGeometry g(canvas, panel);
    if (g.width <= 0 || g.height <= 0) return;
    auto label = [&](float x, float y, float width, const std::wstring &value, COLORREF color) {
        RECT box{LONG(x-width*.5f), LONG(y-12*scale), LONG(x+width*.5f), LONG(y+12*scale)};
        SetTextColor(device, color);
        DrawTextW(device, value.c_str(), -1, &box,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    };
    const float middle = g.x + .5f*g.width;
    const int n = panel.ringSize();
    label(middle, g.y + g.height*.11f, g.width*.64f,
          frame.source == expression::Frame::Source::Unavailable ? L"No live strip data for this firmware" :
          frame.source == expression::Frame::Source::RemoteWithoutStrips ? L"VPX does not send strip data" :
          !frame.speakersLive ? L"Waiting for speaker output" :
          g.rails && !frame.railsLive ? L"Waiting for rail output" :
          panel.direct ? L"Independent speaker rings" : L"Paired speaker rings", muted);
    for (int side = 0; side < 2; ++side) {
        label(g.center(side), g.ringY(), g.radius*1.6f, side ? L"RIGHT" : L"LEFT", text);
        if (g.rails) label(g.railX(side, false), g.y + g.height*.045f, g.width*.18f,
                           side ? L"R" : L"L", muted);
    }
    if (g.rails) label(middle, g.y + g.height*.79f, g.width*.68f,
        panel.direct ? L"Inner rails  48 per side     Outer rails  24 per side" : L"Cabinet rails  48 per side", muted);
    std::wstring detail = L"Select a light to inspect its color";
    if (selected >= 0) {
        const bool speaker = selected < 46;
        const int i = speaker ? selected : selected-46;
        const bool outer = !speaker && i >= 96;
        const int count = speaker ? n : outer ? 24 : 48;
        const auto rgb = speaker ? frame.speakers[i] : frame.rails[i];
        detail = (i/count % 2 ? L"Right " : L"Left ") +
            std::wstring(speaker ? L"speaker " : outer ? L"outer rail " : L"rail ") + std::to_wstring(i%count+1);
        if (speaker ? frame.speakersLive : frame.railsLive)
            detail += L"    R " + std::to_wstring(rgb >> 16) + L"    G " +
                std::to_wstring((rgb >> 8) & 255) + L"    B " + std::to_wstring(rgb & 255);
        else detail += L"    No signal";
    }
    label(middle, g.y + g.height*.91f, g.width*(g.rails ? .7f : .95f), detail, selected < 0 ? muted : text);

    Gdiplus::Graphics graphics(device);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::Pen track(Gdiplus::Color(72, GetRValue(muted), GetGValue(muted), GetBValue(muted)), float(2*scale));
    for (int side = 0; side < 2; ++side) {
        const float r = g.radius*.78f;
        graphics.DrawEllipse(&track, g.center(side)-r, g.ringY()-r, 2*r, 2*r);
        if (g.rails) for (int outer = 0; outer <= int(panel.direct); ++outer) {
            const float x = g.railX(side, outer);
            graphics.DrawLine(&track, x, g.y + g.height*.09f, x, g.y + g.height*.91f);
        }
    }
    g.pixels(panel, [&](int id, float x, float y, float radius) {
        const auto rgb = id < 46 ? frame.speakers[id] : frame.rails[id-46];
        const Gdiplus::Color color(255, rgb >> 16, (rgb >> 8) & 255, rgb & 255);
        drawMarker(graphics, x, y, std::clamp(radius, 1.5f, float(10*scale)),
                   color, rgb != 0, id == selected, scale, bloomPercent);
    });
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
