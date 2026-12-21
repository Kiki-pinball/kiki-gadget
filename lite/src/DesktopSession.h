#pragma once
#include "modules/runtime/host/RuntimeFrames.h"
#include "modules/runtime/host/RuntimeStartupStatus.h"
#include "modules/runtime/host/RuntimeOutputPump.h"
#include "modules/runtime/launch/LaunchSettings.h"
#include <atomic>
#include <functional>

struct ma_device;

namespace kiki::lite {
// One POSIX adapter for both desktop platforms. Keep dlopen in the child
// process so Guided Setup works without VPX or a runtime installed.
class DesktopSession {
public:
    DesktopSession() = default;
    DesktopSession(const DesktopSession &) = delete;
    DesktopSession &operator=(const DesktopSession &) = delete;
    ~DesktopSession();
    bool start(const native::LaunchSettings &launch, std::wstring &error,
               const std::atomic_bool *cancel = nullptr);
    void stop();
    bool running() const;
    std::wstring stateText(bool *failed) const;
    bool pollPrimaryDisplay();
    native::startup::Banner startupBanner();
    void serviceOutputChanges();
    const auto &displaySnapshot() const { return frame_; }
    const auto &secondaryDisplaySnapshot() const { return secondary_; }
    auto displayRates() const { return meter_.rates; }
    void noteDisplayPainted() { ++meter_.painted; }
    bool audioActive() const { return device_ != nullptr; }
    uint64_t audioFrames() const { return played_.load(); }
    kiki_video_stats_t videoStats() const;
    bool switchState(const std::string &id, kiki_switch_diagnostics_t &state) const;
    bool setSwitch(const std::string &id, bool down);
    const auto &profile() const { return profile_; }
    const auto &api() const { return api_; }
    std::function<void(const kiki_devbus_event_t &)> onOutput;
    std::function<void(const native::LightingSample &)> onLights;
private:
    bool openAudio();
    native::startup::StartupWindow startupWindow_;
    native::startup::Banner observed_ = native::startup::Banner::Hidden;
    std::unique_ptr<engine::Engine> engine_;
    uint64_t lightsAfter_ = UINT64_MAX;
    int lease_ = -1;
    native::RuntimeApi api_{};
    kiki_host_session *runtime_ = nullptr;
    ma_device *device_ = nullptr;
    std::atomic<uint64_t> played_{0};
    kiki_machine_profile_info_t profile_{};
    std::vector<uint8_t> pixels_, secondaryPixels_;
    std::shared_ptr<native::DisplaySnapshot> frame_, secondary_;
    native::DisplayMeter meter_;
};
} // namespace kiki::lite
