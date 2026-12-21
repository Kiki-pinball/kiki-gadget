// license:GPLv3+
// Adapted from Kiki-pinball/kiki-vpx-plugin KikiTopperScene (97d07771).
// The artwork remains external. Only the embedded D&D layout is accepted.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <gdiplus.h>
#include "DndPhotoScene.h"
#include "core/Json.h"
#include <algorithm>
#include <cmath>
#include <charconv>
#include <stdexcept>

namespace kiki::native::workspace {
namespace {
float number(const json::Value &value) {
    const auto &s = value.numberToken();
    float result{};
    const auto end = s.data() + s.size();
    const auto parsed = std::from_chars(s.data(),end,result);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(result))
        throw std::invalid_argument("Invalid topper layout number");
    return result;
}
TopperPhotoRect region(const json::Value &value) {
    const auto &r = value.array();
    TopperPhotoRect rect{number(r.at(0)),number(r.at(1)),number(r.at(2)),number(r.at(3))};
    if (rect.x<0 || rect.y<0 || rect.width<=0 || rect.height<=0 ||
        rect.x+rect.width>1.00001f || rect.y+rect.height>1.00001f)
        throw std::invalid_argument("Invalid topper region");
    return rect;
}
bool recipe(const std::string &layout, TopperSceneDefinition &scene) {
    json::Value doc;
    if (!json::parse(layout,&doc)) return false;
    const auto &r = doc.object();
    scene.image = r.at("image").string();
    scene.crop = region(r.at("crop"));
    scene.width = int(number(r.at("width")));
    scene.transitionMs = number(r.at("transitionMs"));
    scene.lightDarkening = number(r.at("lightDarkening"));
    if (scene.width < 256 || scene.width > 4096 || scene.transitionMs < 50 ||
        scene.transitionMs > 2000 || r.at("closedSwitch").string() != "T3") return false;
    for (const auto &entry : r.at("states").array()) {
        const auto &state = entry.object();
        scene.states.push_back({state.at("image").string(), state.at("switch").string(),
            region(state.at("source")),region(state.at("destination"))});
    }
    if (scene.states.size()!=2 || scene.states[0].switchId!="T1" || scene.states[1].switchId!="T2")
        return false;
    for (const auto &item : r.at("letters").array())
        scene.letters.push_back({int(number(item.object().at("lamp"))),region(item.object().at("rect"))});
    for (const auto &letter : scene.letters)
        if (unsigned(letter.lamp)>=1024) return false;
    for (const auto &item : r.at("lights").array()) {
        TopperPhotoLight light;
        light.rect = region(item.object().at("rect"));
        if (const auto *s=item.find("state")) light.state=int(number(*s));
        if (const auto *s=item.find("spread")) light.spread=number(*s);
        if (light.state < -1 || light.state > 2 || light.spread<1 || light.spread>4) return false;
        if (const auto *rgb=item.find("rgb")) {
            light.rgb=true;
            for (int c=0;c<3;++c) light.lamps[c]=int(number(rgb->array().at(c)));
        } else {
            light.lamps[0]=int(number(item.object().at("lamp")));
            if (const auto *color=item.find("color"))
                for (int c=0;c<3;++c) light.color[c]=number(color->array().at(c));
        }
        scene.lights.push_back(light);
    }
    return true;
}

// Only one original is decoded at a time. Retain bounded RGBA scene layers.
bool sample(const std::filesystem::path &path, TopperPhotoRect crop, int width, int &height,
            std::vector<uint8_t> &rgba) {
    Gdiplus::Bitmap photo(path.c_str());
    const auto w=photo.GetWidth(), h=photo.GetHeight();
    if (!w || !h || width <= 0) return false;
    if (!height) height=int(std::lround(width*crop.height*h/(crop.width*w)));
    if (height<=0 || height>4096) return false;
    rgba.resize(size_t(width)*height*4);
    Gdiplus::Bitmap target(width,height,width*4,PixelFormat32bppARGB,rgba.data());
    {
        Gdiplus::Graphics g(&target);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        if (g.DrawImage(&photo,Gdiplus::RectF(0,0,float(width),float(height)),
                crop.x*w,crop.y*h,crop.width*w,crop.height*h,Gdiplus::UnitPixel)!=Gdiplus::Ok) return false;
    }
    for (size_t i=0;i<rgba.size();i+=4) std::swap(rgba[i],rgba[i+2]);
    return true;
}

void toBgra(std::vector<uint8_t> &pixels) {
    for (size_t i=0; i<pixels.size(); i+=4) std::swap(pixels[i],pixels[i+2]);
}

float blend(float a,float b,float amount) { return a+(b-a)*amount; }
float Smooth(float value)
{
    value = std::clamp(value, 0.f, 1.f);
    return value * value * (3.f - 2.f * value);
}
float TopperLetterMask(uint8_t red, uint8_t green, uint8_t blue)
{
    // Restrict to neutral highlights: gold coins and the green outline are not lettering.
    const float low = float(std::min({ red, green, blue }));
    const float high = float(std::max({ red, green, blue }));
    return Smooth((low - 85.f) / 115.f) * (1.f - Smooth((high - low - 25.f) / 60.f));
}

} // namespace

bool DndPhotoScene::PrepareLights(int state, std::vector<uint8_t>& pixels)
{
    for (size_t index = 0; index < definition_.lights.size(); ++index) {
        const auto& definition = definition_.lights[index];
        if (definition.state >= 0 && definition.state != state) continue;
        Light light;
        light.definition = int(index);
        // RGB spill can cross the moving chest even when its emitter is fixed.
        light.state = definition.rgb ? state : definition.state;
        const float centerX = (definition.rect.x + .5f * definition.rect.width) * width_;
        const float centerY = (definition.rect.y + .5f * definition.rect.height) * height_;
        const float radiusX = .5f * definition.rect.width * width_;
        const float radiusY = .5f * definition.rect.height * height_;
        light.x = std::max(0, int(std::floor(centerX - radiusX * definition.spread)));
        light.y = std::max(0, int(std::floor(centerY - radiusY * definition.spread)));
        light.width = std::min(width_, int(std::ceil(centerX + radiusX * definition.spread))) - light.x;
        light.height = std::min(height_, int(std::ceil(centerY + radiusY * definition.spread))) - light.y;
        if (light.width <= 0 || light.height <= 0) return false;
        const size_t count = size_t(light.width) * light.height;
        const bool capture = definition.rgb || definition.state >= 0 || state == 0;
        if (capture) {
            if (count > 8u * 1024 * 1024 - lightPixels_) return false;
            lightPixels_ += count;
        }
        std::vector<uint8_t> detail(count * 4), halo(count);
        for (int row = 0; row < light.height; ++row) for (int column = 0; column < light.width; ++column) {
            // Keep the original center even when the wider light meets an image edge.
            const float dx = (light.x + column + .5f - centerX) / radiusX;
            const float dy = (light.y + row + .5f - centerY) / radiusY;
            const float distance = dx * dx + dy * dy;
            const float core = Smooth((1.f - distance) * 2.f);
            const float tail = std::max(0.f, 1.f - distance / (definition.spread * definition.spread));
            const float feather = definition.spread == 1 ? core : tail * tail;
            auto* pixel = pixels.data() + (size_t(light.y + row) * width_ + light.x + column) * 4;
            const float highlight = float(std::max({pixel[0], pixel[1], pixel[2]}));
            const float mask = feather * Smooth((highlight - 25.f) / 130.f);
            const size_t offset = (size_t(row) * light.width + column) * 4;
            for (int channel = 0; channel < 3; ++channel) {
                // RGB regions remove the photo's baked tint; each live channel
                // then contributes independently, including blue with red/green off.
                detail[offset + channel] = definition.rgb ? uint8_t(highlight) : pixel[channel];
                // Spreading illumination must not spread the unlit dark patch.
                pixel[channel] = uint8_t(pixel[channel] * (1.f - definition_.lightDarkening *
                    core * Smooth((highlight - 25.f) / 130.f)));
            }
            detail[offset + 3] = uint8_t(255.f * mask);
            // Keep spill on photographed scenery, away from the black cutout.
            halo[offset / 4] = uint8_t(32.f * feather * Smooth(highlight / 60.f));
        }
        // Fixed scenery uses one overlay across a crossfade, avoiding a brightness
        // dip from blending two copies of the same translucent light.
        if (!capture) continue;
        toBgra(detail);
        light.detail = std::move(detail);
        light.halo = std::move(halo);
        lights_.push_back(std::move(light));
    }
    return true;
}

bool DndPhotoScene::load(const std::filesystem::path &dir, const std::string &layout)
{
    if (worker_.joinable() || !recipe(layout,definition_) || definition_.letters.size() > MaxLetters) return false;
    width_=definition_.width;
    std::vector<uint8_t> base;
    if (!sample(dir/definition_.image, definition_.crop,width_,height_,base)) return false;
    for (const auto& definition : definition_.letters) {
        Letter letter;
        letter.x = int(definition.rect.x * width_); letter.y = int(definition.rect.y * height_);
        letter.width = std::max(1, int(definition.rect.width * width_));
        letter.height = std::max(1, int(definition.rect.height * height_));
        letter.width = std::min(letter.width, width_ - letter.x);
        letter.height = std::min(letter.height, height_ - letter.y);
        if (letter.width <= 0 || letter.height <= 0) return false;
        std::vector<uint8_t> mask(static_cast<size_t>(letter.width) * letter.height);
        for (int row = 0; row < letter.height; ++row) for (int column = 0; column < letter.width; ++column) {
            auto* pixel = base.data() + (static_cast<size_t>(letter.y + row) * width_ + letter.x + column) * 4;
            const float alpha = TopperLetterMask(pixel[0], pixel[1], pixel[2]);
            mask[(static_cast<size_t>(row) * letter.width + column)] = uint8_t(alpha * 255);
            for (int channel = 0; channel < 3; ++channel)
                pixel[channel] = uint8_t(blend(float(pixel[channel]), 42.f, alpha));
        }
        // A small separable box blur follows each glyph's silhouette, not a rectangular badge.
        std::vector<uint8_t> horizontal = mask, halo = mask;
        const int radius = std::max(2, width_ / 300);
        for (int row = 0; row < letter.height; ++row) for (int column = 0; column < letter.width; ++column) {
            int sum = 0;
            for (int offset = -radius; offset <= radius; ++offset)
                if (column + offset >= 0 && column + offset < letter.width)
                    sum += mask[(static_cast<size_t>(row) * letter.width + column + offset)];
            horizontal[(static_cast<size_t>(row) * letter.width + column)] = uint8_t(sum / (radius * 2 + 1));
        }
        for (int row = 0; row < letter.height; ++row) for (int column = 0; column < letter.width; ++column) {
            int sum = 0;
            for (int offset = -radius; offset <= radius; ++offset)
                if (row + offset >= 0 && row + offset < letter.height)
                    sum += horizontal[(static_cast<size_t>(row + offset) * letter.width + column)];
            halo[(static_cast<size_t>(row) * letter.width + column)] = uint8_t(sum / (radius * 2 + 1));
        }
        letter.mask = std::move(mask);
        letter.halo = std::move(halo);
        letters_.push_back(std::move(letter));
    }
    auto unlitBase = base;
    if (!PrepareLights(0, unlitBase)) return false;
    toBgra(unlitBase);
    states_.push_back(std::move(unlitBase));
    for (const auto& state : definition_.states) {

        const int x = int(state.destination.x * width_), y = int(state.destination.y * height_);
        const int width = std::min(std::max(1, int(state.destination.width * width_)), width_ - x);
        int height = std::min(std::max(1, int(state.destination.height * height_)), height_ - y);
        std::vector<uint8_t> patch;

        const bool ok = sample(dir/state.image, state.source, width, height, patch);

        if (!ok) return false;
        auto pixels = base;
        const float feather = std::max(2.f, width_ * .007f);
        for (int row = 0; row < height; ++row) for (int column = 0; column < width; ++column) {
            const float alpha = Smooth(std::min({ float(column), float(row), float(width - 1 - column),
                float(height - 1 - row) }) / feather);
            for (int channel = 0; channel < 3; ++channel) {
                auto& value = pixels[(static_cast<size_t>(y + row) * width_ + x + column) * 4 + channel];
                value = uint8_t(blend(float(value), float(patch[(static_cast<size_t>(row) * width + column) * 4 + channel]), alpha));
            }
        }
        if (!PrepareLights(int(states_.size()), pixels)) return false;
        toBgra(pixels);
        states_.push_back(std::move(pixels));
    }
    // Emissive scenery (flames and eyes) stays visible over broad reflected RGB light.
    std::stable_sort(lights_.begin(), lights_.end(), [&](const Light& left, const Light& right) {
        return definition_.lights[left.definition].rgb > definition_.lights[right.definition].rgb;
    });
    pulseStarted_.fill(-10000);
    front_.reserve(base.size());
    back_.resize(base.size());
    completed_.resize(base.size());
    worker_ = std::thread(&DndPhotoScene::renderLoop, this);
    return true;
}

DndPhotoScene::~DndPhotoScene()
{
    if (!worker_.joinable()) return;
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_one();
    worker_.join();
}

bool DndPhotoScene::update(const Levels &levels, int target, double nowMs, bool visible)
{
    if (target < 0 || size_t(target) >= states_.size()) return false;
    auto &weights = current_.weights;
    if (lastFrameMs_ < 0 || nowMs < lastFrameMs_) {
        target_ = target;
        startWeights_.fill(0);
        startWeights_[target_] = 1;
        transitionStarted_ = nowMs - definition_.transitionMs;
        pulseStarted_.fill(-10000);
    } else if (target != target_) {
        startWeights_ = weights;
        target_ = target;
        transitionStarted_ = nowMs;
    }
    const float progress = Smooth(float((nowMs - transitionStarted_) / definition_.transitionMs));
    for (size_t i = 0; i < weights.size(); ++i) {
        const float weight = blend(startWeights_[i], i == size_t(target_) ? 1.f : 0.f, progress);
        dirty_ |= weight != weights[i];
        weights[i] = weight;
    }
    for (size_t i = 0; i < letters_.size(); ++i) {
        const int id = definition_.letters[i].lamp;
        if (lastFrameMs_ >= 0 && levels[id] >= 128 && current_.levels[id] < 128)
            pulseStarted_[i] = nowMs;
        const float pulse = levels[id] ? std::max(0.f, 1.f - float((nowMs - pulseStarted_[i]) / 240)) : 0.f;
        dirty_ |= levels[id] != current_.levels[id] || pulse != current_.pulses[i];
        current_.pulses[i] = pulse;
    }
    for (const auto &light : definition_.lights)
        for (int id : light.lamps)
            if (unsigned(id) < levels.size()) dirty_ |= levels[id] != current_.levels[id];
    current_.levels = levels;
    lastFrameMs_ = nowMs;

    std::unique_lock lock(mutex_);
    if (!visible) {
        pending_ = ready_ = false;
        discard_ = true;
        dirty_ = true;
        return false;
    }
    const bool changed = ready_;
    if (ready_) {
        front_.swap(completed_);
        ready_ = false;
    }
    if (dirty_) {
        request_ = current_;
        pending_ = true;
        dirty_ = false;
        lock.unlock();
        wake_.notify_one();
    }
    return changed;
}

void DndPhotoScene::renderLoop()
{
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [&] { return pending_ || stopping_; });
        if (stopping_) return;
        const Frame frame = request_;
        pending_ = discard_ = false;
        lock.unlock();
        compose(frame, back_);
        lock.lock();
        if (discard_) continue;
        back_.swap(completed_);
        ready_ = true;
    }
}

void DndPhotoScene::compose(const Frame &frame, Pixels &result) const
{
    const auto &weights = frame.weights;
    float accumulated = 0;
    for (size_t i = 0; i < states_.size(); ++i) {
        if (weights[i] <= .00001f) continue;
        const auto &source = states_[i];
        if (accumulated == 0) {
            result = source;
        } else {
            const int a = int(256 * weights[i] / (accumulated + weights[i]) + .5f);
            for (size_t k = 0; k < source.size(); ++k)
                result[k] = uint8_t((result[k] * (256-a) + source[k] * a + 128) >> 8);
        }
        accumulated += weights[i];
    }

    // Masks contain only opacity. Detailed layers also carry the photographed
    // color. Blend the small affected regions in native pixels before scaling.
    auto overlay = [&](const Region &rect, const Pixels &src, bool detail,
                       float opacity, float r, float g, float b) {
        const int gain = int(opacity * 256 + .5f);
        if (!gain) return;
        const int tint[] = {int(b*256+.5f), int(g*256+.5f), int(r*256+.5f)};
        const auto *p = src.data();
        for (int y = 0; y < rect.height; ++y) {
            auto *dst = result.data() + (size_t(rect.y+y)*width_ + rect.x)*4;
            for (int x = 0; x < rect.width; ++x, dst += 4, p += detail ? 4 : 1) {
                const int a = (p[detail ? 3 : 0] * gain + 127) / 255;
                if (!a) continue;
                for (int c = 0; c < 3; ++c) {
                    const int color = (detail ? p[c] : 255) * tint[c];
                    dst[c] = uint8_t((color*a + dst[c]*256*(256-a) + 32768) >> 16);
                }
            }
        }
    };
    auto lamp = [&](int id) { return unsigned(id)<frame.levels.size() ? int(frame.levels[id]) : 0; };
    for (const auto& light : lights_) {
        const auto& definition = definition_.lights[light.definition];
        const float weight = light.state < 0 ? 1.f : weights[light.state];
        if (weight <= .00001f) continue;
        std::array<float, 3> color = definition.color;
        float level;
        if (definition.rgb) {
            for (size_t channel = 0; channel < 3; ++channel)
                color[channel] = std::clamp(lamp(definition.lamps[channel]), 0, 255) / 255.f;
            level = std::max({color[0], color[1], color[2]});
            if (level > 0) for (auto& channel : color) channel /= level;
        } else level = std::clamp(lamp(definition.lamps[0]), 0, 255) / 255.f;
        if (level <= 0) continue;
        if (!definition.rgb) {
            overlay(light, light.halo, false, level * weight, color[0], color[1], color[2]);
            overlay(light, light.detail, true, level * weight, 1, 1, 1);
            continue;
        }
        // The broad RGB reflections have grayscale detail and the same tint
        // for both passes. Combine their opacities before touching the frame.
        const unsigned gain = unsigned(level * weight * 256 + .5f);
        const unsigned red = unsigned(color[0]*256+.5f), green = unsigned(color[1]*256+.5f);
        const unsigned blue = unsigned(color[2]*256+.5f);
        const auto *detail = light.detail.data();
        const auto *halo = light.halo.data();
        for (int y = 0; y < light.height; ++y) {
            auto *dst = result.data() + (size_t(light.y+y)*width_ + light.x)*4;
            for (int x = 0; x < light.width; ++x, dst += 4, detail += 4, ++halo) {
                if (!(detail[3] | *halo)) continue;
                const unsigned a = (detail[3]*gain+127)/255;
                const unsigned h = (*halo*gain+127)/255;
                const unsigned keep = ((256-h)*(256-a)+128)>>8;
                const unsigned glow = (255*(256-keep) - (255-detail[0])*a + 128)>>8;
                dst[0] = uint8_t((dst[0]*keep+blue*glow+128)>>8);
                dst[1] = uint8_t((dst[1]*keep+green*glow+128)>>8);
                dst[2] = uint8_t((dst[2]*keep+red*glow+128)>>8);
            }
        }
    }
    for (size_t index = 0; index < letters_.size(); ++index) {
        auto& letter = letters_[index];
        const float level = std::clamp(lamp(definition_.letters[index].lamp), 0, 255) / 255.f;
        const float pulse = frame.pulses[index];
        overlay(letter, letter.halo, false, level * (.65f + .35f * pulse), 1, .48f, .06f);
        overlay(letter, letter.mask, false, level, 1, .73f + .18f * pulse, .20f + .42f * pulse);
    }
}

} // namespace kiki::native::workspace
