#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"

#include "../launch/RomLaunch.h"
#include "../loading/RuntimeInstallation.h"
#include "../checkpoints/CheckpointName.h"

#include <audioclient.h>
#include <bcrypt.h>
#include <mmdeviceapi.h>
#include <objbase.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cwctype>
#include <cstring>
#include <filesystem>
#include <memory>
#include <set>

namespace kiki::native {

using namespace detail;

void RuntimeHost::sampleDisplayRates() {
    if (!running()) return;
    uint64_t published = 0, read = 0, rendered = 0;
    if (system_) {
        if (!system_->displayCounters(&published, &read)) return;
        // System ABI v1 has no separate renderer-present counter.
    } else {
        if (!api_.getDisplayStats) return;
        kiki_display_stats_t stats{};
        stats.struct_size = sizeof(stats);
        if (api_.getDisplayStats(runtime_, 0, &stats) != KIKI_STATUS_OK) return;
        published = stats.published_frames;
        read = stats.read_frames;
        rendered = stats.renderer_presents;
    }
    const ULONGLONG now = GetTickCount64();
    std::lock_guard<std::mutex> guard(displayMutex_);
    meter_.sample(now,published,read,rendered);
}

bool RuntimeHost::acquirePrimaryDisplayFrame() {
    uint64_t after = 0;
    {
        std::lock_guard<std::mutex> guard(displayMutex_);
        after = display_ ? display_->sequence : 0;
    }
    auto next = readDisplaySnapshot(
        engine_->api(),
        session_,0,rawDisplay_,after);
    if (!next) return false;
    const auto width = next->width, height = next->height;
    {
        std::lock_guard<std::mutex> guard(displayMutex_);
        display_ = std::move(next);
    }
    // Publish the frame before any log I/O. A checkpoint restore can also
    // reset the display sequence, so consume the request tick only once.
    if (after == 0 && runRomRequestedAt_) {
        const auto requestedAt = runRomRequestedAt_;
        runRomRequestedAt_ = 0;
        if (log_) {
            const auto now = GetTickCount64();
            std::wstring message = L"[display] first frame " +
                std::to_wstring(width) + L"x" + std::to_wstring(height) + L" received";
            if (now >= requestedAt)
                message += L" request_to_first_frame_ms=" + std::to_wstring(now - requestedAt);
            log_->write(message);
        }
    }
    return true;
}

// A title's second physical screen (Star Wars LE 2017's playfield LCD,
// Stranger Things' projector) is logical display 1 when the runtime reports two
// displays. It is always an RGB24 panel (never a DMD), so it needs no shade
// mapping. Machines with one screen report a single display and this returns
// false, leaving secondaryDisplay_ null.
bool RuntimeHost::acquireSecondaryDisplayFrame() {
    uint64_t after = 0;
    {
        std::lock_guard<std::mutex> guard(displayMutex_);
        after = secondaryDisplay_ ? secondaryDisplay_->sequence : 0;
    }
    auto next = readDisplaySnapshot(
        engine_->api(),
        session_,1,rawSecondaryDisplay_,after);
    if (!next) return false;
    {
        std::lock_guard<std::mutex> guard(displayMutex_);
        secondaryDisplay_ = next;
    }
    // Both Stern surfaces use the same indexed presentation contract as
    // independent-system displays. A projector is auxiliary, not a DMD.
    if (after == 0 && log_)
        log_->write(L"[display] second display " +
                    std::to_wstring(next->width) + L"x" +
                    std::to_wstring(next->height) + L" received");
    return true;
}

bool RuntimeHost::bindDisplay(bool secondary, DisplayTarget draw) {
    // stopDisplayAcquisition joins the presenter before the session, frame
    // counters or a system module can be reset. No UI object is polled here.
    return presenter_.bind(secondary, [this, secondary, draw = std::move(draw),
            last = uint64_t{}, painted = false, previous = startup::Banner::Hidden,
            nextStats = ULONGLONG{}]() mutable {
        if (!secondary && system_ && GetTickCount64() >= nextStats) {
            sampleDisplayRates();
            nextStats = GetTickCount64() + 100;
        }
        const auto frame = secondary ? secondaryDisplaySnapshot() : displaySnapshot();
        const auto banner = secondary ? startup::Banner::Hidden : startupBanner();
        if (!frame || (painted && frame->sequence == last && banner == previous)) return;
        if (!draw(*frame, secondary ? RuntimeDisplayRates{} : displayRates(), banner)) return;
        if (!secondary) noteDisplayPainted(frame->sequence);
        last = frame->sequence;
        previous = banner;
        painted = true;
    }, system_ != nullptr);
}

void RuntimeHost::startDisplayAcquisition() {
    stopDisplayAcquisition();
    if (!running()) return;
    displayAcquisitionRunning_.store(true);
    displayThread_ = std::thread([this]() {
        ULONGLONG nextStats = 0, nextProbe = 0;
        while (displayAcquisitionRunning_.load()) {
            const auto now = GetTickCount64();
            const bool primary = acquirePrimaryDisplayFrame();
            bool secondary = false;
            if (!rawSecondaryDisplay_.pixels.empty() || now >= nextProbe) {
                secondary = acquireSecondaryDisplayFrame();
                if (rawSecondaryDisplay_.pixels.empty()) nextProbe = now + 100;
            }
            if (primary || secondary) presenter_.notify();
            if (now >= nextStats) {
                sampleDisplayRates();
                nextStats = now + 100;
            }
            if (!primary && !secondary) Sleep(1);
        }
    });
}

void RuntimeHost::stopDisplayAcquisition() {
    displayAcquisitionRunning_.store(false);
    if (displayThread_.joinable()) displayThread_.join();
    presenter_.stop();
}

bool RuntimeHost::pollPrimaryDisplay() {
    if (presenting(false)) return false;
    const auto banner = startupBanner();
    const bool bannerChanged = banner != observedStartupBanner_;
    observedStartupBanner_ = banner;
    if (!observedRunning()) return bannerChanged;
    // SystemSession already owns frame acquisition. Sample its counters through
    // the ordinary host poll, including when no new frame arrives.
    if (system_) sampleDisplayRates();
    std::lock_guard<std::mutex> guard(displayMutex_);
    if (system_) display_ = system_->display();
    if (!display_ || !display_->sequence ||
        display_->sequence == observedDisplaySequence_)
        return bannerChanged;
    observedDisplaySequence_ = display_->sequence;
    return true;
}

std::shared_ptr<const DisplaySnapshot> RuntimeHost::displaySnapshot() const {
    if (system_) return system_->display();
    std::lock_guard<std::mutex> guard(displayMutex_);
    return display_;
}

std::vector<std::shared_ptr<const DisplaySnapshot>> RuntimeHost::displaySnapshots() const {
    if (system_) return system_->displays();
    std::lock_guard<std::mutex> guard(displayMutex_);
    std::vector<std::shared_ptr<const DisplaySnapshot>> result;
    if (display_) result.push_back(display_);
    if (secondaryDisplay_) result.push_back(secondaryDisplay_);
    return result;
}

std::shared_ptr<const DisplaySnapshot>
RuntimeHost::secondaryDisplaySnapshot() const {
    if (system_) return system_->secondaryDisplay();
    std::lock_guard<std::mutex> guard(displayMutex_);
    return secondaryDisplay_;
}

RuntimeDisplayRates RuntimeHost::displayRates() const {
    std::lock_guard<std::mutex> guard(displayMutex_);
    return meter_.rates;
}

void RuntimeHost::noteDisplayPainted(uint64_t sequence) {
    if (system_) system_->presented(sequence);
    std::lock_guard<std::mutex> guard(displayMutex_);
    ++meter_.painted;
}


}  // namespace kiki::native
