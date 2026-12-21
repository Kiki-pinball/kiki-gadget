#pragma once
#include "RuntimeLinked.h"
#include "RuntimeHostTypes.h"
#include <memory>

namespace kiki::native {
// Call from the one display consumer. Both desktop hosts publish the same
// immutable BGRA snapshot, including the Stern DMD brightness mapping.
inline std::shared_ptr<DisplaySnapshot> readDisplaySnapshot(
    const engine::Api& api,
    kiki_host_session *session, uint32_t index,
    std::vector<uint8_t> &pixels, uint64_t after, bool *present = nullptr) {
    const auto getDisplay = api.get_display;
    const auto readFrame = api.read_frame;
    kiki_host_frame info{};
    info.size = sizeof(info); info.abi = KIKI_HOST_ABI;
    const bool available = getDisplay(session, index, &info) == KIKI_HOST_OK;
    if (present) *present = available;
    if (!available || !info.bytes || info.bytes > 128u * 1024 * 1024) return {};
    if (pixels.size() < info.bytes) pixels.resize(info.bytes);
    kiki_host_frame frame{};
    frame.size = sizeof(frame); frame.abi = KIKI_HOST_ABI;
    const int32_t status = readFrame(session, index, after, pixels.data(),
        static_cast<uint32_t>(pixels.size()), &frame);
    if (status != KIKI_HOST_OK || frame.sequence <= after) return {};

    const auto bpp = frame.pixel_format == KIKI_DISPLAY_DMD_LEVEL4 ? 1u :
                     frame.pixel_format == KIKI_DISPLAY_RGB24 ? 3u : 0u;
    if (!bpp || !frame.width || !frame.height || frame.width > frame.row_bytes / bpp ||
        frame.bytes > pixels.size() ||
        frame.height > frame.bytes / frame.row_bytes) return {};

    auto next = std::make_shared<DisplaySnapshot>();
    next->index = index;
    next->role = index == 0 ? 1 : 3;
    next->width = frame.width;
    next->height = frame.height;
    next->sequence = frame.sequence;
    next->bgra.resize(static_cast<size_t>(frame.width) * frame.height * 4);
    static constexpr uint8_t litSlots[16] = {0, 1, 2, 3, 4, 5, 6, 7,
                                             5, 6, 7, 8, 9, 10, 11, 12};
    for (uint32_t y = 0; y < frame.height; ++y) {
        for (uint32_t x = 0; x < frame.width; ++x) {
            const size_t output = (static_cast<size_t>(y) * frame.width + x) * 4;
            if (frame.pixel_format == KIKI_DISPLAY_DMD_LEVEL4) {
                const uint8_t shade = pixels[static_cast<size_t>(y) * frame.row_bytes + x] & 0x0f;
                const uint8_t lit = litSlots[shade];
                next->bgra[output + 0] = 0;
                next->bgra[output + 1] = static_cast<uint8_t>(lit * 120 / 12);
                next->bgra[output + 2] = static_cast<uint8_t>(lit * 255 / 12);
            } else {
                const size_t input = static_cast<size_t>(y) * frame.row_bytes + x * 3;
                next->bgra[output + 0] = pixels[input + 2];
                next->bgra[output + 1] = pixels[input + 1];
                next->bgra[output + 2] = pixels[input + 0];
            }
            next->bgra[output + 3] = 255;
        }
    }
    return next;
}

struct DisplayMeter {
    RuntimeDisplayRates rates;
    uint64_t painted = 0;
    void sample(uint64_t now, uint64_t published, uint64_t read, uint64_t rendered) {
        if (!displayRateTick_ || published < lastPublishedFrames_ ||
            read < lastReadFrames_ || rendered < lastRenderedFrames_) {
            rates = {};
            displayRateTick_ = now;
            lastPublishedFrames_ = published;
            lastReadFrames_ = read;
            lastRenderedFrames_ = rendered;
            lastPaintedFrames_ = painted;
            return;
        }
        const uint64_t elapsed = now - displayRateTick_;
        if (elapsed < 500) return;
        const double scale = 1000.0 / static_cast<double>(elapsed);
        rates.sourceFps =
            (published - lastPublishedFrames_) * scale;
        rates.hostFps = (read - lastReadFrames_) * scale;
        rates.renderFps =
            (rendered - lastRenderedFrames_) * scale;
        rates.drawFps = (painted - lastPaintedFrames_) * scale;
        rates.sourceAvailable = true;
        rates.hostAvailable = true;
        rates.renderAvailable = rendered != 0;
        rates.drawAvailable = painted != 0;
        displayRateTick_ = now;
        lastPublishedFrames_ = published;
        lastReadFrames_ = read;
        lastRenderedFrames_ = rendered;
        lastPaintedFrames_ = painted;
    }
private:
    uint64_t displayRateTick_ = 0, lastPublishedFrames_ = 0, lastReadFrames_ = 0;
    uint64_t lastRenderedFrames_ = 0, lastPaintedFrames_ = 0;
};
} // namespace kiki::native
