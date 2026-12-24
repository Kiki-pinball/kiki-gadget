#include "DesktopSession.h"
#include "Strings.h"
#include "platform/ImportFile.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/game_import/images/CardSupport.h"
#include <miniaudio.h>
#include <chrono>
#include <fcntl.h>
#include <unistd.h>
#include <sys/file.h>

namespace kiki::lite {
using namespace native;
DesktopSession::~DesktopSession() { stop(); }

void DesktopSession::stop() {
    startupWindow_ = {};
    // Uninit joins the only PCM reader before the runtime or code can go away.
    if (device_) {
        ma_device_uninit(device_);
        delete device_;
        device_ = nullptr;
    }
    if (engine_) {
        // The audio reader is drained. Retry a transient BUSY before
        // releasing the saved-state lease. Other errors keep ownership.
        auto closed = engine_->close();
        if (closed == KIKI_HOST_BUSY) closed = engine_->close();
        if (closed != KIKI_HOST_OK) return;
    }
    runtime_ = nullptr;
    engine_.reset();
    if (lease_ >= 0) close(lease_);
    lease_ = -1;
    profile_ = {};
    api_ = {};
    frame_.reset();
    secondary_.reset();
    pixels_.clear();
    secondaryPixels_.clear();
    meter_ = {};
    played_ = 0;
    lightsAfter_ = UINT64_MAX;
}

bool DesktopSession::openAudio() {
    auto info = engine::record<kiki_host_audio>();
    if (engine_->api().get_audio_format(runtime_, &info) || info.format != KIKI_HOST_S16_LE ||
        !info.channels || info.channels > 2 || !info.sample_rate) return false;
    auto config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_s16;
    config.playback.channels = info.channels;
    config.sampleRate = info.sample_rate;
    config.pUserData = this;
    config.dataCallback = [](ma_device *device, void *out, const void *, ma_uint32 frames) {
        auto &self = *static_cast<DesktopSession *>(device->pUserData);
        auto *samples = static_cast<int16_t *>(out);
        const auto channels = device->playback.channels;
        auto audio = engine::record<kiki_host_audio>();
        const auto read = frames <= UINT32_MAX / channels / sizeof(int16_t) &&
            !self.engine_->api().read_audio(self.runtime_, samples, frames * channels * sizeof(int16_t), &audio) &&
            audio.channels == channels && audio.format == KIKI_HOST_S16_LE && audio.frames <= frames
                ? audio.frames : 0u;
        self.played_.fetch_add(read,std::memory_order_relaxed);
        if (read < frames) std::fill(samples+read*channels,samples+frames*channels,0);
    };
    auto device = std::make_unique<ma_device>();
    if (ma_device_init(nullptr,&config,device.get()) != MA_SUCCESS) return false;
    if (ma_device_start(device.get()) != MA_SUCCESS) {
        ma_device_uninit(device.get());
        return false;
    }
    device_ = device.release();
    return true;
}

bool DesktopSession::start(const LaunchSettings &launch, std::wstring &error,
                           const std::atomic_bool *cancel) {
    stop();
    const auto fail = [&](std::wstring text) {
        error = std::move(text);
        stop();
        return false;
    };
    const auto cancelled = [cancel] { return cancel && cancel->load(); };
    if (cancelled()) { error.clear(); return false; }
    const auto path = io::path(launch.runtimePath);
    if (!path.is_absolute()) return fail(strings::incompatibleRuntime);
    if (engine_) { error = strings::busyState; return false; }
    engine_ = std::make_unique<engine::Engine>();
    std::string reason;
    if (!engine_->load(path, reason) || engine_->api().spike_tools(&api_, sizeof(api_)) ||
        api_.size != sizeof(api_) || api_.revision != 1)
        return fail(std::wstring(strings::incompatibleRuntime) + L" " + wide(reason));

    if (cancelled()) return fail({});
    const auto profile = utf8(launch.profileId);
    const auto game = utf8(launch.gamePath);
    const auto root = utf8(launch.sysrootPath);
    const auto state = utf8(launch.statePath);
    for (size_t i=0;i<api_.machineProfileCount();++i) {
        kiki_machine_profile_info_t info{};
        info.struct_size = sizeof(info);
        if (api_.machineProfileGetInfo(i,&info) == KIKI_STATUS_OK &&
            info.profile_id_utf8 && profile == info.profile_id_utf8) {
            profile_ = info;
            break;
        }
    }
    const bool set = game == root || launch.sysrootPath == launch.gamePath + rom_set::vpmuSuffix;
    auto machine = engine::record<kiki_host_profile>();
    if (!profile_.profile_id_utf8 || engine_->api().find_profile(nullptr,profile.c_str(),&machine) ||
        !machine.system_id || !card::supports(machine.system_id) ||
        !(machine.formats & (set ? KIKI_HOST_ROM_SET : KIKI_HOST_EXTRACTED)))
        return fail(strings::needProfile);
    if (cancelled()) return fail({});
    std::error_code ec;
    std::filesystem::create_directories(state,ec);
    if (ec) return fail(strings::busyState);
    lease_ = open(state.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if (lease_ < 0 || flock(lease_,LOCK_EX|LOCK_NB) < 0) return fail(strings::busyState);

    auto options = engine::record<kiki_host_options>();
    options.required_capabilities = KIKI_HOST_CAP_AUDIO_S16 | KIKI_HOST_CAP_CPU_FRAME |
                                    KIKI_HOST_CAP_REALTIME_SWITCH | KIKI_HOST_CAP_SIGNALS;
    options.system_id = machine.system_id;
    options.profile_id = profile.c_str();
    options.game_path = game.c_str();
    options.sysroot_path = root.c_str();
    options.state_path = state.c_str();
    options.flags = launch.videoDecode ? KIKI_HOST_OPTION_VIDEO_DECODE : 0;
    if (cancelled()) return fail({});
    auto status = engine_->open(options);
    runtime_ = engine_->session();
    if (cancelled()) return fail({});
    if (!status) status = engine_->start();
    if (status != KIKI_STATUS_OK) {
        const auto *why = runtime_ ? api_.lastError(runtime_) : nullptr;
        if (!why || !*why) why = api_.statusString(status);
        return fail(why ? wide(why) : strings::runtimeFailed);
    }
    if (cancelled()) return fail({});
    openAudio();
    if (cancelled()) return fail({});
    return true;
}

bool DesktopSession::running() const {
    kiki_host_status status{};
    status.size = sizeof(status); status.abi = KIKI_HOST_ABI;
    return runtime_ && !engine_->api().get_status(runtime_, &status) && status.state == KIKI_HOST_RUNNING;
}
std::wstring DesktopSession::stateText(bool *failed) const {
    *failed = runtime_ && api_.state(runtime_) == KIKI_RUNTIME_FAILED;
    if (!*failed) return {};
    const char *why = api_.lastError(runtime_);
    return why && *why ? wide(why) : strings::runtimeFailed;
}
native::startup::Banner DesktopSession::startupBanner() {
    if (!runtime_) return native::startup::Banner::Hidden;
    kiki_runtime_startup_status_t snapshot{};
    snapshot.struct_size = sizeof(snapshot);
    using namespace std::chrono;
    const auto now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    const auto result = engine_->api().spike_startup_status(runtime_, &snapshot, sizeof(snapshot));
    return startupWindow_.update(result, snapshot, now);
}

bool DesktopSession::pollPrimaryDisplay() {
    if (!running()) return false;
    kiki_display_stats_t stats{};
    stats.struct_size = sizeof(stats);
    if (api_.getDisplayStats(runtime_,0,&stats) == KIKI_STATUS_OK) {
        using namespace std::chrono;
        meter_.sample(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count(),
                      stats.published_frames,stats.read_frames,stats.renderer_presents);
    }
    auto aux = readDisplaySnapshot(engine_->api(),runtime_,1,secondaryPixels_,secondary_ ? secondary_->sequence : 0);
    if (aux) secondary_ = std::move(aux);
    auto next = readDisplaySnapshot(engine_->api(),runtime_,0,pixels_,frame_ ? frame_->sequence : 0);
    if (!next) return false;
    frame_ = std::move(next);
    return true;
}
kiki_video_stats_t DesktopSession::videoStats() const {
    kiki_video_stats_t stats{};
    stats.struct_size = sizeof(stats);
    if (runtime_) api_.getVideoStats(runtime_,&stats);
    return stats;
}
bool DesktopSession::switchState(const std::string &id, kiki_switch_diagnostics_t &state) const {
    state.struct_size = sizeof(state);
    return running() && api_.getSwitchDiagnosticsId(runtime_,id.c_str(),&state) == KIKI_STATUS_OK;
}
bool DesktopSession::setSwitch(const std::string &id, bool down) {
    return running() && engine_->api().set_switch_id(runtime_,id.c_str(),down) == KIKI_HOST_OK;
}
void DesktopSession::serviceOutputChanges() {
    if (!running()) return;
    drainRuntimeOutputs(api_,runtime_,[](const auto &) {},[this](const auto &events,size_t count) {
        if (onOutput) for (size_t i=0;i<count;++i) onOutput(events[i]);
    });
    LightingSample sample;
    if (!sample.read(api_,runtime_,lightsAfter_)) { lightsAfter_ = UINT64_MAX; return; }
    lightsAfter_ = sample.levels.active_fades ? UINT64_MAX : sample.levels.sequence;
    if (onLights && sample.complete()) onLights(sample);
}
} // namespace kiki::lite
