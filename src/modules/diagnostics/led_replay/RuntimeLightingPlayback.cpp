#define NOMINMAX
#include "RuntimeLightingPlayback.h"
#include "../../../core/SignedUpdateContract.h"
#include <kiki/kiki_runtime.h>
#include <windows.h>
#include <Tools.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <stdexcept>

namespace kiki::native::led_replay {
bool lightingStream(const Comparison &comparison, LightingStream *stream, std::wstring *error,
    std::wstring_view profile) {
    *stream = {};
    if (!comparison.timed || comparison.packets.empty()) {
        *error = L"Runtime playback requires a recording with complete timestamps."; return false;
    }
    const auto &packets = comparison.packets;
    const bool clean = std::any_of(packets.begin(), packets.end(), [](const auto &p) {return p.stage == L"replay-input";});
    const bool nodes = std::any_of(packets.begin(), packets.end(), [](const auto &p) {return p.stage == L"request" && p.domain == L"node";});
    const bool wire = std::any_of(packets.begin(), packets.end(), [](const auto &p) {return p.stage == L"request" && p.domain == L"wire";});
    std::size_t omitted = 0;
    for (std::size_t i = 0; i < packets.size(); ++i) {
        const auto &p = packets[i];
        if (p.stage == L"capture-error" || p.stage.find(L"dropped") != p.stage.npos) {
            *error = L"Capture contains missing traffic. Runtime playback cannot reconstruct a reliable input stream."; return false;
        }
        if (p.stage == L"request" && p.domain != L"node" && p.domain != L"wire") ++omitted;
        const bool selected = clean ? p.stage == L"replay-input" : nodes ?
            p.stage == L"request" && p.domain == L"node" : wire ?
            p.stage == L"request" && p.domain == L"wire" : p.stage == L"output";
        if (!selected) continue;
        if (!profile.empty() && !p.profile.empty() && p.profile != L"unknown" &&
            (p.profile.size() != profile.size() || _wcsnicmp(p.profile.data(), profile.data(), profile.size()) != 0)) {
            *error = L"Conflicting recording game: " + p.profile + L". Replay game: " + std::wstring(profile) +
                L". Source line " + std::to_wstring(p.lineNumber) + L"."; return false;
        }
        if (clean && p.domain != L"node") {
            *error = L"Replay input uses unsupported domain '" + p.domain + L"' at source line " + std::to_wstring(p.lineNumber) + L"."; return false;
        }
        if (p.malformed || p.truncated || !p.timestamped || p.decodeError == L"Unsupported recording format") {
            *error = L"Incomplete input bytes at source line " + std::to_wstring(p.lineNumber); return false;
        }
        LightingInput input;
        input.cursor = i + 1; input.ms = p.offsetMs;
        input.slot = static_cast<unsigned>(p.slot); input.command = static_cast<unsigned>(p.command);
        input.payload = p.payload;
        input.flags = (p.optionalMaskValid ? 1u : 0u) | (p.processingDisabled ? 2u : 0u);
        input.optionalMask = p.optionalMask;
        if (!clean && !nodes && wire) {
            // Strip only transport framing; all command semantics belong to the DLL.
            if (p.payload.empty() || !(p.payload[0] & 0x80)) {++omitted; continue;}
            if (p.payload.size() < 5 || p.payload[1] < 2 || p.payload.size() != std::size_t(p.payload[1]) + 3) {
                *error = L"This wire record is not one complete node frame (line " + std::to_wstring(p.lineNumber) + L")."; return false;
            }
            input.slot = p.payload[0] & 127; input.command = p.payload[2];
            input.payload.assign(p.payload.begin() + 3, p.payload.end() - 2);
        }
        if (input.slot > 127 || input.command > 255 || input.payload.size() > 253) {
            *error = L"Node input exceeds the runtime playback interface."; return false;
        }
        if (!stream->inputs.empty() && input.ms < stream->inputs.back().ms) {
            *error = L"Recording timestamps move backwards."; return false;
        }
        stream->inputs.push_back(std::move(input));
    }
    if (stream->inputs.empty()) {*error = L"No usable node input commands were recorded."; return false;}
    stream->endMs = packets.back().offsetMs;
    stream->packetCount = packets.size();
    stream->description = clean ? L"Clean node input: every recorded command is replayed once." :
        (nodes || wire) ? L"Node requests replayed once; transport replies are inspection only. Unrecorded configuration uses profile defaults." :
        L"Legacy recording: replaying raw bytes from output records. Commands omitted by the old recorder cannot be recovered.";
    if (omitted) stream->description += L" Additional transport traffic is outside this node-lighting replay interface.";
    stream->description += L" Playback starts from reset lamp state; a mid-run capture may lack its initial state.";
    return true;
}

std::wstring lightingPlaybackStatus(const RuntimeLightingTimeline &a, const RuntimeLightingTimeline &b) {
    if (!a.error.empty() && a.error == b.error) return L"A and B unavailable: " + a.error;
    if (!a.error.empty()) return L"A unavailable: " + a.error + (b.error.empty() ? L" B is ready." : L" B unavailable: " + b.error);
    if (!b.error.empty()) return L"B unavailable: " + b.error + L" A is ready.";
    if (a.samples.empty() || b.samples.empty()) return L"Choose a log and Analyze to prepare runtime playback.";
    const auto missing = std::max(a.unsupportedLamps.size(), b.unsupportedLamps.size());
    return missing ? L"Ready. " + std::to_wstring(missing) +
        L" inventory entries have no runtime lighting output; see Frame details. Other lamps play normally." :
        L"Ready. A and B use the same recorded inputs. See Frame details for capture coverage.";
}

std::vector<RuntimeLightingPoint> lightingDifferences(const RuntimeLightingTimeline &a,
    const RuntimeLightingTimeline &b) {
    std::vector<RuntimeLightingPoint> points;
    if (a.samples.empty() || b.samples.empty()) return points;
    std::size_t ai = 0, bi = 0;
    const RuntimeLightingSample *av = nullptr, *bv = nullptr;
    bool differing = false;
    while (ai < a.samples.size() || bi < b.samples.size()) {
        const auto key = [](const auto &s) {return RuntimeLightingPoint{s.ms, s.cursor};};
        const auto point = bi == b.samples.size() || (ai < a.samples.size() && key(a.samples[ai]) < key(b.samples[bi])) ?
            key(a.samples[ai]) : key(b.samples[bi]);
        while (ai < a.samples.size() && key(a.samples[ai]) == point) av = &a.samples[ai++];
        while (bi < b.samples.size() && key(b.samples[bi]) == point) bv = &b.samples[bi++];
        bool now = false;
        if (av && bv) for (std::size_t i = 0; i < std::min(av->values.size(), bv->values.size()); ++i)
            if (a.hasLamp(i) && b.hasLamp(i) && av->values[i] != bv->values[i]) {now = true; break;}
        if (now && !differing) points.push_back(point);
        differing = now;
    }
    return points;
}

const RuntimeLightingSample *RuntimeLightingTimeline::at(std::uint64_t ms, std::size_t cursor) const {
    const auto it = std::upper_bound(samples.begin(), samples.end(), std::make_pair(ms, cursor),
        [](const auto &key, const auto &sample) {return key < std::make_pair(sample.ms, sample.cursor);});
    return it == samples.begin() ? nullptr : &*std::prev(it);
}

namespace {
struct Engine {
    HMODULE library = nullptr;
    kiki_lighting_replay_t *context = nullptr;
    decltype(&kiki_lighting_replay_create) create = nullptr;
    decltype(&kiki_lighting_replay_feed) feed = nullptr;
    decltype(&kiki_lighting_replay_sample) sample = nullptr;
    decltype(&kiki_lighting_replay_destroy) destroy = nullptr;
    ~Engine() {if (context) destroy(context); if (library) FreeLibrary(library);}
    template<class T> T symbol(const char *name) {return reinterpret_cast<T>(reinterpret_cast<void *>(GetProcAddress(library, name)));}
    void open(const std::wstring &path, const std::wstring &profile) {
        library = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!library) throw std::runtime_error("The runtime DLL could not be loaded.");
        kiki::spike::Tools tools{};
        if (!kiki::engine::resolveTools(library, tools))
            throw std::runtime_error("Incompatible Kiki engine");
        create = tools.lightingCreate;
        feed = tools.lightingFeed;
        sample = tools.lightingSample;
        destroy = tools.lightingDestroy;
        if (!tools.lightingVersion || tools.lightingVersion() != KIKI_LIGHTING_REPLAY_VERSION ||
            !create || !feed || !sample || !destroy)
            throw std::runtime_error("This build does not support runtime lighting playback. Its historical fades cannot be supplied by Gadget.");
        const int size = WideCharToMultiByte(CP_UTF8, 0, profile.data(), static_cast<int>(profile.size()), nullptr, 0, nullptr, nullptr);
        std::string utf8(size, '\0');
        WideCharToMultiByte(CP_UTF8, 0, profile.data(), static_cast<int>(profile.size()), utf8.data(), size, nullptr, nullptr);
        if (create(utf8.c_str(), &context) != KIKI_STATUS_OK)
            throw std::runtime_error("This runtime cannot replay the selected game profile.");
    }
};
}

bool renderLightingRuntime(const std::wstring &path, const std::wstring &profile,
    const LightingStream &stream, const std::vector<LampInfo> &inventory,
    RuntimeLightingTimeline *result, const std::function<bool(std::uint64_t)> &progress) {
    *result = {}; result->path = path;
    try {
        if (stream.inputs.empty() || inventory.empty()) throw std::runtime_error("Recording or lamp inventory is empty.");
        if (!update::sha256File(path, &result->sha256)) throw std::runtime_error("Cannot fingerprint the selected runtime DLL.");
        Engine engine; engine.open(path, profile);
        std::vector<std::pair<bool, unsigned>> addresses;
        for (const auto &lamp : inventory) {
            std::string digits(lamp.manualId.begin(), lamp.manualId.end());
            unsigned id = 0; const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), id);
            const bool gi = lamp.kind == L"GI";
            const bool valid = parsed.ec == std::errc{} && parsed.ptr == digits.data() + digits.size() &&
                id < (gi ? KIKI_LIGHTING_REPLAY_GI : KIKI_LIGHTING_REPLAY_LAMPS);
            result->available.push_back(valid);
            if (!valid) result->unsupportedLamps.push_back(lamp.name + L" (" + std::to_wstring(lamp.slot) + L"-LP-" +
                std::to_wstring(lamp.index) + L", manual ID " + (lamp.manualId.empty() ? L"missing" : lamp.manualId) + L")");
            addresses.emplace_back(gi, valid ? id : KIKI_LIGHTING_REPLAY_LAMPS);
        }
        if (std::none_of(result->available.begin(), result->available.end(), [](bool available) {return available;}))
            throw std::runtime_error("No inventory entries have an address in this runtime lighting output interface.");
        std::array<std::uint8_t, KIKI_LIGHTING_REPLAY_LAMPS> lamps{};
        std::array<std::uint8_t, KIKI_LIGHTING_REPLAY_GI> gi{};
        std::size_t cursor = 0, allocated = 0;
        std::uint64_t tick = 0;
        std::uint32_t active = 0;
        auto sample = [&](std::uint64_t ms) {
            if (progress && !progress(ms)) throw std::runtime_error("Runtime playback preparation cancelled.");
            kiki_output_levels_t info{}; info.struct_size = sizeof(info);
            if (engine.sample(engine.context, ms * 1000000, lamps.data(), lamps.size(), gi.data(), gi.size(), &info) != 0)
                throw std::runtime_error("Runtime could not sample its lamp output.");
            active = info.active_fades;
            RuntimeLightingSample s; s.ms = ms; s.cursor = cursor;
            s.values.reserve(addresses.size());
            for (const auto &[isGi, id] : addresses) s.values.push_back(id == KIKI_LIGHTING_REPLAY_LAMPS ? 0 : isGi ? gi[id] : lamps[id]);
            allocated += s.values.size() + sizeof(s);
            if (allocated > 256u * 1024u * 1024u) throw std::runtime_error("Runtime playback samples exceed 256 MiB; use a shorter recording.");
            result->samples.push_back(std::move(s));
        };
        sample(0);
        for (const auto &input : stream.inputs) {
            while (tick < input.ms) {sample(tick); tick += 20;}
            if (engine.feed(engine.context, input.ms * 1000000, static_cast<uint8_t>(input.slot),
                static_cast<uint8_t>(input.command), input.payload.data(), input.payload.size(), input.flags, input.optionalMask) != 0)
                throw std::runtime_error("Runtime rejected node input at record " + std::to_string(input.cursor) + ".");
            cursor = input.cursor;
            sample(input.ms);
            if (tick == input.ms) tick += 20;
        }
        cursor = stream.packetCount;
        while (tick <= stream.endMs || (active && tick <= stream.endMs + 10000)) {sample(tick); tick += 20;}
        result->tailLimited = active != 0;
        std::string after;
        if (!update::sha256File(path, &after) || after != result->sha256)
            throw std::runtime_error("The runtime DLL changed during playback preparation. Analyze again.");
        return true;
    } catch (const std::exception &e) {
        const std::string message = e.what(); result->error.assign(message.begin(), message.end());
        result->samples.clear(); return false;
    }
}
}
