#define WIN32_LEAN_AND_MEAN
#include "LedReplay.h"
#include "ProtocolKnowledge.h"
#include "../../../platform/windows/PortableEnvironment.h"
#include <kiki/kiki_runtime.h>
#include <windows.h>
#include <Tools.h>
#include <algorithm>
#include <charconv>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <regex>
#include <tuple>

namespace kiki::native::led_replay {
namespace {
struct RecordFormat {
    const wchar_t *requestDomain = nullptr;
    const char *slot = "slot=";
    int base = 10;
    const char *command = "cmd=0x";
    const char *payload = "bytes=[";
};
std::string_view field(std::string_view line, std::string_view key) {
    auto at = line.find(key);
    if (at == line.npos) return {};
    at += key.size();
    return line.substr(at, line.find_first_of(" \t\r", at) - at);
}
template <typename T> bool number(std::string_view value, int base, T *out) {
    if (value.empty()) return false;
    auto parsed = std::from_chars(value.data(), value.data() + value.size(), *out, base);
    return parsed.ec == std::errc() && parsed.ptr == value.data() + value.size();
}
bool bracket(std::string_view line, std::string_view key, std::string_view *value) {
    auto at = line.find(key);
    if (at == line.npos) return false;
    at += key.size();
    auto end = line.find(']', at);
    if (end == line.npos) return false;
    *value = line.substr(at, end - at);
    return true;
}
bool parsePayload(std::string_view text, PacketComparison *packet) {
    std::istringstream tokens{std::string(text)};
    std::string token;
    while (tokens >> token) {
        if (token == "...") { packet->truncated = true; return true; }
        unsigned value = 0;
        if (!number(token, 16, &value) || value > 255 || packet->payload.size() == 65536) return false;
        packet->payload.push_back(static_cast<std::uint8_t>(value));
    }
    return true;
}
bool capturedEvents(std::string_view line, PacketComparison *packet) {
    std::string_view items;
    if (!bracket(line, "items=[", &items))
        return packet->capturedKind != L"parsed" && packet->capturedKind != L"parsed-grouped";
    std::istringstream tokens{std::string(items)};
    std::string token;
    while (tokens >> token) {
        auto colon = token.find(':');
        Event event;
        event.slot = packet->slot;
        event.source = L"captured";
        if (colon == token.npos || !number(std::string_view(token).substr(0, colon), 10, &event.index) ||
            !number(std::string_view(token).substr(colon + 1), 10, &event.level) ||
            event.index < 0 || event.index > 65535 || event.level < 0 || event.level > 255) return false;
        packet->captured.push_back(event);
    }
    if (!bracket(line, "fades=[", &items)) return true;
    std::istringstream fades{std::string(items)};
    std::size_t i = 0;
    while (fades >> token) {
        auto a = token.find(':'), b = token.find(':', a == token.npos ? 0 : a + 1);
        int index = -1, fade = -1, time = -1;
        if (a == token.npos || b == token.npos || i >= packet->captured.size() ||
            !number(std::string_view(token).substr(0, a), 10, &index) ||
            !number(std::string_view(token).substr(a + 1, b - a - 1), 10, &fade) ||
            !number(std::string_view(token).substr(b + 1), 10, &time) ||
            index != packet->captured[i].index || fade < 0 || fade > 255 || time < 0 || time > 255) return false;
        packet->captured[i].fade = fade;
        packet->captured[i].fadeTime = time;
        packet->captured[i++].fadeKnown = true;
    }
    return i == packet->captured.size();
}
bool sameEvents(std::vector<Event> left, std::vector<Event> right) {
    const auto order = [](const Event &a, const Event &b) {
        return std::tie(a.kind, a.slot, a.index, a.level) < std::tie(b.kind, b.slot, b.index, b.level);
    };
    std::sort(left.begin(), left.end(), order);
    std::sort(right.begin(), right.end(), order);
    return left.size() == right.size() && std::equal(left.begin(), left.end(), right.begin(),
        [](const Event &a, const Event &b) {
            return a.kind == b.kind && a.slot == b.slot && a.index == b.index && a.level == b.level &&
                (!a.fadeKnown || !b.fadeKnown || (a.fade == b.fade && a.fadeTime == b.fadeTime));
        });
}
bool ledCommand(int command) {
    return command == 0x4c || command == 0x72 || (command >= 0x80 && command <= 0xc0);
}
}

std::wstring commandName(const PacketComparison &p) {
    return protocolKnowledge(p).name;
}

std::wstring commandStatus(const PacketComparison &p) {
    if (p.malformed) return L"Malformed record; raw evidence retained";
    if (p.truncated) return L"Truncated payload; current decode unavailable";
    if (p.stage.find(L"dropped") != p.stage.npos) return L"Dropped; output state may be incomplete";
    if (p.stage != L"output") return L"Transport observation; does not apply lamp targets";
    if (!p.currentAvailable) return p.decodeError.empty() ? L"Current decode unavailable" : p.decodeError;
    if (!ledCommand(p.command)) return L"No modeled LED operation; bytes retained";
    if (!p.stateComplete) return L"Partial sequence after missing evidence; comparison unavailable";
    if (!p.capturedComplete) return L"Captured output incomplete; comparison unavailable";
    if (p.current.empty()) return L"No LED targets emitted; may be filtered or unhandled";
    return p.differs ? L"DIFFERENT targets/fade selectors" : L"Matching recorded targets";
}
std::wstring commandSummary(const PacketComparison &p, std::size_t index) {
    wchar_t command[24]{};
    if (p.command >= 0 && p.command <= 255) swprintf_s(command, L"0x%02X", p.command);
    else wcscpy_s(command, L"--");
    return L"#" + std::to_wstring(index + 1) + L"  " + std::to_wstring(p.offsetMs) +
        L"ms  " + p.domain + L"/" + p.stage + L"  " + command + L"  " + commandName(p);
}

bool recordingProfile(std::istream &input, std::wstring_view fallback,
                      RecordingProfile *result, std::wstring *error,
                      const LogProgress &progress) {
    *result = {};
    const auto fail = [&](const std::wstring &message) {
        *result = {}; if (error) *error = message; return false;
    };
    std::string line;
    std::uint64_t bytes = 0, reported = 0;
    std::size_t lineNumber = 0;
    while (std::getline(input, line)) {
        ++lineNumber; bytes += line.size() + (input.eof() ? 0 : 1);
        if (bytes - reported >= 1024 * 1024 || lineNumber % 1024 == 0) {
            reported = bytes;
            if (progress && !progress(bytes)) return fail(L"Loading the LED recording was cancelled.");
        }
        auto marker = line.find("[led_decode]");
        if (marker == line.npos) marker = line.find("[nodebus_record]");
        if (marker == line.npos) continue;
        auto id = wide(std::string(field(std::string_view(line).substr(marker), "profile=")));
        if (id.empty() || _wcsicmp(id.c_str(), L"unknown") == 0) continue;
        std::transform(id.begin(), id.end(), id.begin(), [](wchar_t c) {return std::towupper(c);});
        if (result->fromLog && result->id != id)
            return fail(L"Recording contains conflicting game profiles at source line " +
                        std::to_wstring(lineNumber) + L": " + result->id + L" and " + id + L".");
        result->id = std::move(id); result->fromLog = true;
    }
    if (input.bad() || (!input.eof() && input.fail())) return fail(L"The recording could not be read completely.");
    if (progress && !progress(bytes)) return fail(L"Loading the LED recording was cancelled.");
    if (!result->fromLog) result->id = fallback;
    if (result->id.empty()) return fail(L"This log has no game identifier. Select its game in Gadget, then Analyze.");
    if (error) error->clear();
    return true;
}

bool recordingProfileFile(const std::wstring &path, std::wstring_view fallback,
                          RecordingProfile *result, std::wstring *error,
                          const LogProgress &progress) {
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    if (!input) {*result = {}; if (error) *error = L"The LED recording could not be opened."; return false;}
    return recordingProfile(input, fallback, result, error, progress);
}

ReplayGame recordingGame(const RecordingProfile &profile, const std::wstring &logPath,
                         const ReplayGame &fallback, const std::vector<ReplayGame> &games) {
    ReplayGame result{profile.id, profile.id, {}, {}, profile.fromLog};
    int best = -1;
    auto normalized = [](std::wstring path) {
        path = std::filesystem::path(path).lexically_normal().generic_wstring();
        std::transform(path.begin(), path.end(), path.begin(), [](wchar_t c) {return std::towlower(c);});
        return path;
    };
    const auto log = normalized(logPath);
    const auto consider = [&](const ReplayGame &game, bool selected) {
        if (_wcsicmp(game.profile.c_str(), profile.id.c_str()) != 0) return;
        auto directory = normalized(game.tableDirectory);
        if (!directory.empty() && directory.back() != L'/') directory += L'/';
        const bool contains = !directory.empty() && log.rfind(directory, 0) == 0;
        const int score = (contains ? 4 : selected ? 2 : 0) + (!game.gamePath.empty() ? 1 : 0);
        if (score <= best) return;
        best = score; result = game; result.profile = profile.id; result.fromLog = profile.fromLog;
    };
    consider(fallback, true);
    for (const auto &game : games) consider(game, false);
    return result;
}

bool compareLog(std::string_view logBytes, std::wstring_view profileId,
                DecodePacket decodePacket, void *context, Comparison *comparison, std::wstring *error) {
    std::istringstream input{std::string(logBytes)};
    return compareLog(input, profileId, decodePacket, context, comparison, error);
}

bool compareLogFile(const std::wstring &path, std::wstring_view profileId,
                    DecodePacket decodePacket, void *context, Comparison *comparison,
                    std::wstring *error, const LogProgress &progress) {
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    if (!input) {
        if (comparison) *comparison = {};
        if (error) *error = L"The selected LED log cannot be opened.";
        return false;
    }
    return compareLog(input, profileId, decodePacket, context, comparison, error, progress);
}

bool compareLog(std::istream &lines, std::wstring_view profileId,
                DecodePacket decodePacket, void *context, Comparison *comparison,
                std::wstring *error, const LogProgress &progress) try {
    if (!comparison || profileId.empty()) {
        if (error) *error = L"Choose the recording's game profile.";
        return false;
    }
    *comparison = {};
    std::string line;
    const std::regex clock(R"((\d+):(\d{2}):(\d{2})\.(\d{3}))");
    std::uint64_t first = 0, previous = 0, rollover = 0;
    bool haveTime = false;
    bool stateComplete = true;
    TargetLevels capturedLevels, currentLevels;
    std::size_t lineNumber = 0;
    std::uint64_t bytesRead = 0, lastProgress = 0;
    const auto reportProgress = [&] {
        if (!progress || progress(bytesRead)) return true;
        *comparison = {};
        if (error) *error = L"Loading the LED recording was cancelled.";
        return false;
    };
    if (!reportProgress()) return false;
    while (std::getline(lines, line)) {
        ++lineNumber;
        bytesRead += line.size() + (lines.eof() ? 0 : 1);
        if (bytesRead - lastProgress >= 1024 * 1024 || lineNumber % 1024 == 0) {
            lastProgress = bytesRead;
            if (!reportProgress()) return false;
        }
        auto marker = line.find("[led_decode]");
        bool transport = false;
        if (marker == line.npos) { marker = line.find("[nodebus_record]"); transport = marker != line.npos; }
        RecordFormat format;
        if (marker == line.npos) {
            marker = line.find("[led_capture]");
            if (marker == line.npos) continue;
            transport = true;
        }
        PacketComparison p;
        p.rawLine = wide(line);
        p.platform = wide(std::string(field(line, "platform=")));
        p.lineNumber = lineNumber;
        p.profile = wide(std::string(field(line, "profile=")));
        p.capturedKind = wide(std::string(field(line.substr(marker), transport ? "[nodebus_record] " : "[led_decode] ")));
        if (transport) {
            comparison->transportRecords = true;
            p.stage = format.requestDomain ? L"request" : p.capturedKind;
            p.domain = format.requestDomain ? format.requestDomain : wide(std::string(field(line, "domain=")));
            p.currentAvailable = false;
        }
        std::smatch match;
        std::string prefix = line.substr(0, marker);
        if (std::regex_search(prefix, match, clock)) {
            std::uint64_t hours = 0, minutes = 0, seconds = 0, millis = 0;
            if (number(std::string(match[1]), 10, &hours) && hours < 100000 &&
                number(std::string(match[2]), 10, &minutes) && minutes < 60 &&
                number(std::string(match[3]), 10, &seconds) && seconds < 60 &&
                number(std::string(match[4]), 10, &millis)) {
                auto time = ((hours * 60 + minutes) * 60 + seconds) * 1000 + millis + rollover;
                if (haveTime && time + 12 * 3600000ULL < previous) { rollover += 24 * 3600000ULL; time += 24 * 3600000ULL; }
                if (!haveTime) first = time;
                if (!haveTime || time >= previous) {
                    p.timestamped = true; p.offsetMs = time - first; previous = time; haveTime = true;
                }
            }
        }
        if (!p.timestamped) {
            comparison->timed = false;
            p.offsetMs = comparison->packets.empty() ? 0 : comparison->packets.back().offsetMs;
        }
        const auto commandKey = transport ? format.command : "inner_cmd=0x";
        bool slotOk = number(field(line, format.slot), format.base, &p.slot);
        bool commandOk = number(field(line, commandKey), 16, &p.command);
        std::string_view bytes;
        p.malformed = !slotOk || (!transport && (p.slot < 0 || p.slot > 127)) ||
            !commandOk || (!transport && (p.command < 0 || p.command > 255)) ||
            !bracket(line, format.payload, &bytes) || !parsePayload(bytes, &p);
        int declaredLength = 0;
        if (!field(line, "length=").empty() &&
            (!number(field(line, "length="), 10, &declaredLength) || declaredLength < 0 ||
             static_cast<std::size_t>(declaredLength) != p.payload.size())) p.malformed = true;
        int innerLength = 0;
        if (!transport && !field(line, "inner_len=").empty() && !p.truncated) {
            if (!number(field(line, "inner_len="), 10, &innerLength) || innerLength < 2 ||
                p.payload.size() != static_cast<std::size_t>(innerLength) || p.payload.front() != p.command) p.malformed = true;
            else { p.payload.erase(p.payload.begin()); p.payload.pop_back(); }
        }
        int version = 0;
        if (!field(line, "format=").empty() &&
            (!number(field(line, "format="), 10, &version) || version != (transport ? 2 : 1))) {
            p.decodeError = L"Unsupported recording format"; p.currentAvailable = false;
        }
        for (const auto key : {"optional_valid=", "processing_disabled=", "overflow="}) {
            const auto value = field(line, key);
            if (!value.empty() && value != "0" && value != "1") p.malformed = true;
        }
        p.optionalMaskValid = field(line, "optional_valid=") == "1";
        if (p.optionalMaskValid && !number(field(line, "optional_mask=0x"), 16, &p.optionalMask)) p.malformed = true;
        p.processingDisabled = field(line, "processing_disabled=") == "1";
        if (p.stage == L"malformed" || p.stage == L"capture-error") p.malformed = true;
        if (p.malformed || p.truncated || p.stage == L"capture-error" ||
            p.stage.find(L"dropped") != p.stage.npos ||
            p.decodeError == L"Unsupported recording format") stateComplete = false;
        if (!transport) {
            const bool targetsValid = capturedEvents(line, &p);
            if (!targetsValid) p.captured.clear();
            p.capturedComplete = targetsValid && field(line, "overflow=") != "1" &&
                p.capturedKind != L"incomplete";
            if (!p.profile.empty() && _wcsicmp(p.profile.c_str(), L"unknown") != 0 &&
                (p.profile.size() != profileId.size() || _wcsnicmp(p.profile.data(), profileId.data(), profileId.size()) != 0)) {
                p.currentAvailable = false; p.decodeError = L"Recorded profile does not match selected game";
            }
            if (p.malformed || p.truncated || !p.decodeError.empty()) p.currentAvailable = false;
            if (p.currentAvailable && (!decodePacket || !decodePacket(profileId, &p, &p.decodeError, context))) {
                p.currentAvailable = false; p.current.clear();
            }
            if (!p.currentAvailable) ++comparison->rejectedPackets;
            if (!p.currentAvailable || !p.capturedComplete) stateComplete = false;
            p.differs = stateComplete && p.currentAvailable && p.capturedComplete && ledCommand(p.command) && !sameEvents(p.captured, p.current);
        }
        if (p.malformed) { ++comparison->malformedPackets; p.captured.clear(); p.current.clear(); }
        p.stateComplete = stateComplete;
        comparison->capturedEvents += p.captured.size();
        comparison->currentEvents += p.current.size();
        comparison->differingPackets += p.differs ? 1 : 0;
        noteRepeatedTargets(&p, &capturedLevels, &currentLevels);
        comparison->packets.push_back(std::move(p));
    }
    if (lines.bad() || (!lines.eof() && lines.fail())) {
        *comparison = {};
        if (error) *error = L"The LED log could not be read completely.";
        return false;
    }
    if (!reportProgress()) return false;
    if (comparison->packets.empty()) {
        if (error) *error = L"No protocol or LED records were found in this log.";
        return false;
    }
    if (error) error->clear();
    return true;
} catch (const std::bad_alloc &) {
    if (comparison) *comparison = {};
    if (error) *error = L"There is not enough memory to load this LED recording.";
    return false;
} catch (const std::length_error &) {
    if (comparison) *comparison = {};
    if (error) *error = L"This LED recording exceeds the available storage capacity.";
    return false;
} catch (const std::ios_base::failure &) {
    if (comparison) *comparison = {};
    if (error) *error = L"The LED log could not be read completely.";
    return false;
}

RuntimeDecoder::~RuntimeDecoder() { close(); }
void RuntimeDecoder::close() {
    if (session_ && destroy_) {
        using Destroy = void(KIKI_CALL *)(kiki_nodebus_decoder_t *);
        reinterpret_cast<Destroy>(destroy_)(static_cast<kiki_nodebus_decoder_t *>(session_));
    }
    session_ = nullptr;
    profile_.clear();
    if (library_) FreeLibrary(static_cast<HMODULE>(library_));
    library_ = decode_ = create_ = destroy_ = nullptr;
}
bool RuntimeDecoder::open(const std::wstring &path, std::wstring *error) {
    close();
    library_ = LoadLibraryW(path.c_str());
    if (!library_) {
        if (error) *error = L"The selected runtime library could not be loaded.";
        return false;
    }
    kiki::spike::Tools tools{};
    if (!kiki::engine::resolveTools(static_cast<HMODULE>(library_), tools)) {
        close();
        if (error) *error = L"Incompatible Kiki engine";
        return false;
    }
    create_ = reinterpret_cast<void*>(tools.decoderCreate);
    decode_ = reinterpret_cast<void*>(tools.decoderDecode);
    destroy_ = reinterpret_cast<void*>(tools.decoderDestroy);
    // A runtime without the stateful decoder exports still provides
    // inventories and captured-only viewing.
    if (error) error->clear();
    return true;
}

bool RuntimeDecoder::lamps(std::wstring_view profileId,
                           std::vector<LampInfo> *lamps, std::wstring *error) const {
    if (!library_ || !lamps) return false;
    auto module = static_cast<HMODULE>(library_);
    kiki::spike::Tools tools{};
    if (!kiki::engine::resolveTools(module, tools)) return false;
    const auto count = tools.machineProfileCount;
    const auto info = tools.machineProfileGetInfo;
    const auto lamp = tools.machineProfileGetLamp;
    if (!count || !info || !lamp) {
        if (error) *error = L"The selected runtime does not provide a lamp inventory.";
        return false;
    }
    const std::string profile = utf8(std::wstring(profileId));
    lamps->clear();
    for (size_t p = 0; p < count(); ++p) {
        kiki_machine_profile_info_t entry{};
        entry.struct_size = sizeof(entry);
        if (info(p, &entry) != KIKI_STATUS_OK || !entry.profile_id_utf8 ||
            _stricmp(entry.profile_id_utf8, profile.c_str())) continue;
        for (size_t i = 0; i < entry.lamp_count; ++i) {
            kiki_machine_lamp_info_t item{};
            item.struct_size = sizeof(item);
            if (lamp(profile.c_str(), i, &item) != KIKI_STATUS_OK) continue;
            const wchar_t *kind = item.kind == KIKI_MACHINE_LAMP_GI ? L"GI" :
                item.kind == KIKI_MACHINE_LAMP_RGB_R ? L"RGB_R" :
                item.kind == KIKI_MACHINE_LAMP_RGB_G ? L"RGB_G" :
                item.kind == KIKI_MACHINE_LAMP_RGB_B ? L"RGB_B" :
                item.kind == KIKI_MACHINE_LAMP_FLASHER ? L"FLASHER" :
                item.kind == KIKI_MACHINE_LAMP_DIGITAL ? L"DIGITAL" : L"FEATURE";
            lamps->push_back({static_cast<int>(item.slot), static_cast<int>(item.index),
                wide(item.manual_id_utf8 ? item.manual_id_utf8 : ""),
                wide(item.name_utf8 ? item.name_utf8 : ""), kind});
        }
        if (error) error->clear();
        return true;
    }
    if (error) *error = L"The selected runtime does not contain this game profile.";
    return false;
}


bool RuntimeDecoder::decode(std::wstring_view profileId, PacketComparison *packet, std::wstring *error) {
    if (!packet) return false;
    packet->current.clear();
    if (!create_ || !decode_ || !destroy_) {
        if (error) *error = L"Runtime lacks stateful replay; captured output remains available";
        return false;
    }
    if (!session_) {
        using Create = int32_t(KIKI_CALL *)(const char *, kiki_nodebus_decoder_t **);
        kiki_nodebus_decoder_t *created = nullptr;
        auto status = reinterpret_cast<Create>(create_)(utf8(std::wstring(profileId)).c_str(), &created);
        if (status != KIKI_STATUS_OK || !created) {
            if (error) *error = L"This profile is not supported by the stateful Spike decoder";
            return false;
        }
        session_ = created;
        profile_ = profileId;
    }
    if (profileId != profile_) {
        if (error) *error = L"Decoder profile changed; reload recording";
        return false;
    }
    if (packet->processingDisabled && packet->command != 0x4c) return true;
    using Decode = int32_t(KIKI_CALL *)(kiki_nodebus_decoder_t *, uint8_t, uint8_t,
        const uint8_t *, size_t, uint32_t, uint64_t, kiki_nodebus_decode_event_t *, size_t, size_t *);
    std::vector<kiki_nodebus_decode_event_t> events(KIKI_NODEBUS_DECODE_MAX_EVENTS);
    size_t count = 0;
    auto status = reinterpret_cast<Decode>(decode_)(static_cast<kiki_nodebus_decoder_t *>(session_),
        static_cast<uint8_t>(packet->slot), static_cast<uint8_t>(packet->command),
        packet->payload.data(), packet->payload.size(), packet->optionalMaskValid, packet->optionalMask,
        events.data(), events.size(), &count);
    if (status != KIKI_STATUS_OK || count > events.size()) {
        if (error) *error = L"Current runtime rejected the normalized payload";
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        const auto &e = events[i];
        if (e.target.struct_size != sizeof(e.target) || e.target.event_version != KIKI_LED_DECODE_EVENT_VERSION) {
            packet->current.clear();
            if (error) *error = L"Runtime returned an incompatible target event";
            return false;
        }
        Event event;
        event.kind = e.target.kind;
        event.slot = static_cast<int>(e.target.slot);
        event.index = static_cast<int>(e.target.index);
        event.level = static_cast<int>(e.target.level);
        event.source = wide(std::string(e.target.source, strnlen(e.target.source, sizeof(e.target.source))));
        event.fade = static_cast<int>(e.fade);
        event.fadeTime = static_cast<int>(e.fade_time);
        event.fadeKnown = true;
        packet->current.push_back(std::move(event));
    }
    if (error) error->clear();
    return true;
}
bool RuntimeDecoder::callback(std::wstring_view profileId, PacketComparison *packet, std::wstring *error, void *context) {
    return context && static_cast<RuntimeDecoder *>(context)->decode(profileId, packet, error);
}
}  // namespace kiki::native::led_replay
