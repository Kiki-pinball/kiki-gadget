#include "ProtocolKnowledge.h"

#include <algorithm>
#include <sstream>

namespace kiki::native::led_replay {
namespace {
using P = CommandPurpose;
constexpr auto U = P::Unknown, L = P::Lights, O = P::Other, S = P::Shared;
constexpr const wchar_t *unverified = L"Not verified; do not assume identical handling.";
constexpr const wchar_t *separate = L"Separate Spike 1 device implementation; current runtimes support offline inspection and replay.";
constexpr const wchar_t *shared2 = L"Spike 2 output decoder and wire-slot routing.";
constexpr const wchar_t *nodeEvidence = L"Kiki nodebus_output.c and spike2_uart.c.";
constexpr const wchar_t *spike1Evidence = L"Kiki spike1_devices.c.";
struct Entry { int first, last; CommandKnowledge knowledge; };

struct Frame {
    std::wstring_view domain;
    int command;
    const std::uint8_t *data;
    std::size_t size;
};
Frame frame(const PacketComparison &p) {
    Frame f{p.domain, p.command, p.payload.data(), p.payload.size()};
    if (p.domain == L"wire" && p.platform == L"spike2" && p.stage == L"response" &&
        p.slot >= 0 && p.command >= 0 && p.command <= 255)
        f.domain = L"node"; // Recorder supplied the originating node command.
    // Spike 2 transport records carry the entire UART request, not just payload.
    if (p.domain == L"wire" && p.platform == L"spike2" && p.stage == L"request" &&
        p.payload.size() >= 5 && (p.payload[0] & 0x80) && p.payload[1] >= 2 &&
        std::size_t(p.payload[1]) + 3 == p.payload.size() && p.payload[2] == p.command) {
        f.domain = L"node"; f.data += 3; f.size = p.payload[1] - 2;
    }
    return f;
}


CommandKnowledge describe([[maybe_unused]] unsigned command, CommandKnowledge knowledge) {
    return knowledge;
}

const CommandKnowledge unknown = describe(0x100, {
    L"Unknown command", L"Purpose or frame layout has not been assigned. Keep this record visible. Empty output alone is inconclusive.",
    {U,U}, {unverified,unverified}, L"No reviewed dictionary entry."});
const Entry nodes[] = {
    {0x00,0x00,describe(0x00, {L"Poll / discovery", L"Discover a node. Discovery and traffic state can affect later lighting delivery.", {S,S}, {separate,L"UART enumeration"},nodeEvidence})},
    {0x11,0x11,describe(0x11, {L"GetInputState", L"Read switch/input state; a query is meaningful even when no lamp targets are emitted.", {O,O}, {L"Active-low input bitmap from Spike 1 devices",L"Spike 2 switch-state response"},nodeEvidence})},
    {0x12,0x12,describe(0x12, {L"GetInputMask", L"Input-mask readback named in the Spike 1 protocol notes; cross-generation behavior unverified.", {O,U}, {unverified,unverified},spike1Evidence})},
    {0x13,0x13,describe(0x13, {L"GetLEDMask", L"LED-mask readback named in protocol notes; a readback is not an LED write.", {L,U}, {unverified,unverified},spike1Evidence})},
    {0x14,0x14,describe(0x14, {L"Enumeration setup", L"Node enumeration/setup state; retained because it can affect which lighting boards are reachable.", {S,S}, {unverified,L"Handled by Spike 2 UART"},nodeEvidence})},
    {0x30,0x3c,describe(0x30, {L"Stepper command family", L"Protocol notes assign this range to stepper status/configuration/motion. Exact command and board behavior require verification.", {O,U}, {unverified,L"Selected 0x31/0x32/0x34/0x36 paths are profile-dependent"},spike1Evidence})},
    {0x40,0x40,describe(0x40, {L"Coil trigger / driver write", L"Trigger a driver or update its pulse/hold parameters.", {O,O}, {L"coildef: pulse power, pulse duration, hold power, hold duration; durations add",L"Shared driver decoder uses calibrated PWM fields and profile pulse/hold rules"},nodeEvidence})},
    {0x41,0x41,describe(0x41, {L"Coil configuration / sequence", L"Configure a coil/reflex/sequence. Configuration is not necessarily physical actuation.", {O,O}, {L"Programs coildef and node-local reflex switches; does not actuate",L"Shared sequence/reflex decoder; profile-dependent actuation policy"},nodeEvidence})},
    {0x42,0x42,describe(0x42, {L"Coil PWM frequency", L"Coil configuration named in Spike 1 protocol notes.", {O,U}, {unverified,unverified},spike1Evidence})},
    {0x44,0x44,describe(0x44, {L"Coil overcurrent behavior", L"Coil protection configuration named in Spike 1 protocol notes.", {O,U}, {unverified,unverified},spike1Evidence})},
    {0x45,0x45,describe(0x45, {L"Driver pulse / servo command", L"Spike 2 driver pulse payload: index, period LE16, level. Servo destinations use their own profile routing.", {U,O}, {unverified,shared2},nodeEvidence})},
    {0x46,0x46,describe(0x46, {L"Coil mask / inhibit", L"Driver mask/inhibit configuration, not a bitmap of energized outputs. The shared output decoder intentionally emits no physical actuation.", {O,O}, {L"Named coil-mask command; physical actuation is not inferred",L"No actuation in shared driver decoder"},nodeEvidence})},
    {0x47,0x48,describe(0x47, {L"Coil mask / overcurrent configuration", L"0x47 reads the coil mask; 0x48 sets overcurrent timing in the Spike 1 protocol notes.", {O,U}, {unverified,unverified},spike1Evidence})},
    {0x4c,0x4c,describe(0x4c, {L"SetLEDSingle", L"Spike 2 payload starts with lamp index and level (0-255). An optional third byte also contributes to active state; its physical meaning is not fully assigned.", {U,L}, {L"Not handled by Spike 1 output dispatch",shared2},nodeEvidence})},
    {0x4d,0x4d,describe(0x4d, {L"Driver off / servo command", L"Release the indexed driver in the shared decoder. Servo-board destinations use profile-specific behavior.", {U,O}, {unverified,shared2},nodeEvidence})},
    {0x51,0x57,describe(0x51, {L"Motor command", L"Spike 1: 0x51 configure, 0x52 status, 0x53 home, 0x54 away, 0x55 go, 0x56 stop, 0x57 update. Status polls advance synthetic motor feedback; they are not no-ops.", {O,U}, {L"Synthetic position/encoder model in Spike 1 devices",unverified},spike1Evidence})},
    {0x72,0x72,describe(0x72, {L"SetLEDMask", L"Byte i, bit j addresses lamp i*8+j. On verified pinnode firmware, bit 1 suppresses the light and bit 0 releases it; brightness and fades are retained. Other board families can differ.", {L,L}, {L"LPC1313 firmware 0.52.0: 96-bit inhibition mask in the current hotfix; older runtimes use direct on/off levels",L"Spike 2 pinnodes: inhibition after brightness control; legacy mask-only and other board behavior differs"},nodeEvidence})},
    {0x80,0xbf,describe(0x80, {L"SetLEDMultiple2", L"Opcode bits select LED selection, brightness and fade grammar. Decoders try known variants and require exact payload consumption. Fade selectors/counts are retained; real firmware animation is not simulated here.", {L,L}, {L"Separate grammar verified against GB 1.17.0; some variants remain unresolved",shared2},nodeEvidence})},
    {0xc0,0xc0,describe(0xc0, {L"LED effect / SetLEDMultiple", L"Shared decoder reads start index, an unassigned byte, effect selector, then consecutive lamp levels. It applies levels but does not simulate the effect animation.", {L,L}, {L"Named in protocol notes; not handled by Spike 1 output dispatch",L"Partial: target levels only"},nodeEvidence})},
    {0xc1,0xc1,describe(0xc1, {L"SetRGB", L"RGB write named in protocol notes. Shared decoder currently logs and ignores it; this is an implementation gap, not proof of a hardware no-op.", {L,L}, {L"No handler in Spike 1 output dispatch",L"Unimplemented; ignored by shared output decoder"},nodeEvidence})},
    {0xc2,0xc2,describe(0xc2, {L"SetRGBSweep", L"RGB sweep effect named in protocol notes; not modeled by the shared output decoder.", {L,L}, {unverified,L"Unimplemented; ignored"},nodeEvidence})},
    {0xc3,0xc4,describe(0xc3, {L"RGB effect suspend / resume", L"0xC3 suspends and 0xC4 resumes RGB effects in protocol notes. Shared output decoder ignores both.", {L,L}, {unverified,L"Unimplemented; ignored"},nodeEvidence})},
    {0xc5,0xce,describe(0xc5, {L"Unassigned LED-family command", L"Exact purpose is unassigned. Shared output decoder logs this range and emits no targets; keep it in the light-focused view.", {U,U}, {unverified,L"Unimplemented; ignored"},nodeEvidence})},
    {0xcf,0xcf,describe(0xcf, {L"SetRGBPalette", L"RGB palette load named in protocol notes. Shared decoder ignores it; a real board can change subsequent effects.", {L,L}, {unverified,L"Unimplemented; ignored"},nodeEvidence})},
    {0xd0,0xd1,describe(0xd0, {L"LED event / accessory message", L"Scheduled LED/accessory event family from protocol notes; exact generation-specific payloads unverified.", {L,U}, {unverified,unverified},spike1Evidence})},
    {0xf0,0xf0,describe(0xf0, {L"Traffic control", L"0x10 clears the addressed block; 0x11 clears all blocks; 0x20 blocks a slot; 0x22 preserves block state. This affects enumeration and later command delivery, so it remains in the light-focused view.", {S,S}, {L"Separate enumeration path; exact parity unverified",L"UART blocked-slot state"},nodeEvidence})},
    {0xf1,0xf1,describe(0xf1, {L"Enumeration reset", L"Reset discovery state; shared bus infrastructure can affect lighting delivery.", {S,S}, {unverified,L"Resets UART enumeration cursor"},nodeEvidence})},
    {0xf2,0xf2,describe(0xf2, {L"Node-specific accessory / LCD / QR", L"Meaning depends on destination, profile and subcommand. Includes LCD insert and QR reader behavior; do not assign one global purpose.", {S,S}, {L"LCD insert and QR-related subsets",L"Profile-specific accessory/QR subsets"},nodeEvidence})},
    {0xf3,0xf8,describe(0xf3, {L"Key / data / flash family", L"Named programming/identity family from protocol notes. Exact opcode and generation handling need verification.", {S,S}, {unverified,unverified},spike1Evidence})},
    {0xf9,0xf9,describe(0xf9, {L"Board identity", L"Read full board identification; responses depend on the profile and destination.", {O,O}, {L"Synthetic board identity reply",L"Synthetic board identity reply"},nodeEvidence})},
    {0xfa,0xfa,describe(0xfa, {L"Coil current / stack telemetry", L"Telemetry names come from protocol notes.", {U,U}, {unverified,unverified},nodeEvidence})},
    {0xfc,0xfd,describe(0xfc, {L"Node key / identity query", L"Identity/key response used by node initialization. Do not apply the request layout to response bytes.", {U,U}, {unverified,unverified},nodeEvidence})},
    {0xfe,0xfe,describe(0xfe, {L"GetVersion", L"Read firmware version, board capabilities and timing/identity fields. Layout depends on the node and generation.", {O,O}, {L"Synthetic board reply including 1000 ticks/second",L"Profile-specific version reply"},nodeEvidence})},
    {0xff,0xff,describe(0xff, {L"GetStatus", L"Read board status/counters. Polling can update diagnostic state; no LED output does not make a query a no-op.", {O,O}, {L"Cumulative addressed-message count; request counts itself",L"Synthetic node status reply"},nodeEvidence})}
};

int generation(const PacketComparison &p) {
    if (p.platform == L"spike1") return 0;
    if (p.platform == L"spike2") return 1;
    return -1;
}
const wchar_t *purposeName(CommandPurpose purpose) {
    switch (purpose) {
    case P::Lights: return L"Lighting";
    case P::Other: return L"Known non-lighting";
    case P::Shared: return L"Shared bus / mixed purpose (included in Lights + unknown)";
    default: return L"Unknown or unverified (included in Lights + unknown)";
    }
}
}

const CommandKnowledge &protocolKnowledge(const PacketComparison &p) {
    const auto f = frame(p);
    if (f.domain == L"node") {
        for (const auto &entry : nodes)
            if (f.command >= entry.first && f.command <= entry.last) return entry.knowledge;
    }
    return unknown;
}

bool knownNonLighting(const PacketComparison &p) {
    if (p.malformed || p.truncated || p.decodeError == L"Unsupported recording format" || p.stage.find(L"dropped") != p.stage.npos ||
        !p.captured.empty() || !p.current.empty()) return false;
    const auto &k = protocolKnowledge(p);
    const int gen = generation(p);
    if (gen >= 0) return k.purpose[gen] == O;
    return std::all_of(k.purpose.begin(), k.purpose.end(), [](auto purpose) { return purpose == O; });
}

bool matchesTrafficFilter(const PacketComparison &p, TrafficFilter filter) {
    if (filter == TrafficFilter::All) return true;
    if (filter == TrafficFilter::LightsAndUnknown) return !knownNonLighting(p);
    if (p.malformed || p.truncated || p.decodeError == L"Unsupported recording format" ||
        p.stage.find(L"dropped") != p.stage.npos) return false;
    const auto hasLamp = [](const auto &events) {
        return std::any_of(events.begin(), events.end(), [](const Event &e) { return e.kind == 1; });
    };
    if (hasLamp(p.captured) || (p.currentAvailable && hasLamp(p.current))) return true;
    const int gen = generation(p);
    const auto &k = protocolKnowledge(p);
    if (gen >= 0) return k.purpose[gen] == L;
    return std::all_of(k.purpose.begin(), k.purpose.end(), [](auto purpose) { return purpose == L; });
}

std::wstring noopLabel(const PacketComparison &p) {
    if (p.malformed || p.truncated || p.decodeError == L"Unsupported recording format" || p.stage.find(L"dropped") != p.stage.npos) return {};
    if (p.repeatedTargets) return L"Repeated lamp targets";
    if (!p.captured.empty() || !p.current.empty()) return {};
    const auto f = frame(p);
    const int gen = generation(p);
    if ((p.stage == L"request" || p.stage == L"replay-input") && gen >= 1 && f.domain == L"node" &&
        f.command == 0xf0 && f.size == 1 && f.data[0] == 0x22)
        return L"Traffic block state unchanged";
    if ((p.stage == L"request" || p.stage == L"replay-input" || p.stage == L"output") && gen >= 1 &&
        f.domain == L"node" && f.command >= 0xc1 && f.command <= 0xcf)
        return L"Ignored in Kiki (unimplemented)";
    return {};
}

std::wstring frameExplanation(const PacketComparison &p) {
    const auto &k = protocolKnowledge(p);
    const auto f = frame(p);
    const int gen = generation(p);
    std::wstring text = std::wstring(k.name) + L"\r\n" + k.meaning + L"\r\n\r\n";
    text += L"Recorded platform: " + (gen >= 0 ? p.platform : L"not recorded; generation-specific fields remain unverified") + L"\r\n";
    text += L"Purpose: " + std::wstring(gen >= 0 ? purposeName(k.purpose[gen]) :
        knownNonLighting(p) ? L"Known non-lighting on all reviewed generations" : L"Uncertain generation; retained") + L"\r\n";
    for (std::size_t i = 0; i < k.implementation.size(); ++i)
        text += L"Spike " + std::to_wstring(i + 1) + L": " + k.implementation[i] + L"\r\n";
    text += L"Offline decoding and playback depend on the selected runtime. Verify support for the recorded platform before replay.\r\n";
    if (p.stage == L"replay-input")
        text += L"Clean decoder input: raw payload and recorded configuration are fed once to each selected runtime. Output records remain separate inspection evidence.\r\n";
    if (p.stage == L"response" || p.stage == L"notification")
        text += L"This is a reply/notification. Request field layouts are not applied to these bytes.\r\n";
    else if (!p.malformed && !p.truncated && (p.stage == L"request" || p.stage == L"replay-input" || p.stage == L"output")) {
        const auto le16 = [&](std::size_t offset) {
            return unsigned(f.data[offset]) | (unsigned(f.data[offset + 1]) << 8);
        };
        if (f.domain == L"node" && gen == 0 && (f.command == 0x40 || f.command == 0x41) && f.size >= 9)
            text += L"This frame: coil index " + std::to_wstring(f.data[0]) + L", pulse power " +
                std::to_wstring(f.data[1]) + L", pulse duration " + std::to_wstring(le16(2)) +
                L", hold power " + std::to_wstring(f.data[4]) + L", hold duration " + std::to_wstring(le16(5)) +
                L", pattern offset " + std::to_wstring(le16(7)) + L" (raw protocol units).\r\n";
        if (f.domain == L"node" && gen == 0 && f.command == 0x55 && f.size >= 6)
            text += L"This frame: motor index " + std::to_wstring(f.data[0]) + L", position " +
                std::to_wstring(le16(1)) + L", power " + std::to_wstring(f.data[3]) +
                L", timeout " + std::to_wstring(le16(4)) + L" (raw protocol units).\r\n";
        if (f.domain == L"node" && gen >= 1 && f.command == 0x45 && f.size >= 4)
            text += L"This frame: driver index " + std::to_wstring(f.data[0]) + L", period " +
                std::to_wstring(le16(1)) + L", level " + std::to_wstring(f.data[3]) +
                L" (driver interpretation; servo routing may differ).\r\n";
        if (f.domain == L"node" && gen >= 1 && f.command == 0x4d && f.size)
            text += L"This frame: release driver index " + std::to_wstring(f.data[0]) + L"; servo routing may differ.\r\n";
        if (f.domain == L"node" && f.command == 0x4c && gen >= 1 && f.size >= 2)
            text += L"This frame: lamp index " + std::to_wstring(f.data[0]) + L", level " + std::to_wstring(f.data[1]) +
                (f.size >= 3 ? L", extra active-state byte " + std::to_wstring(f.data[2]) : L"") + L".\r\n";
        if (f.domain == L"node" && f.command == 0x72)
            text += L"This frame: " + std::to_wstring(f.size) + L" mask bytes (" + std::to_wstring(f.size * 8) +
                L" encoded target bits); actual accepted width/routing depends on generation.\r\n";
        if (f.domain == L"node" && f.command == 0xc0 && gen >= 1 && f.size >= 3)
            text += L"This frame: start index " + std::to_wstring(f.data[0]) + L", unassigned byte " +
                std::to_wstring(f.data[1]) + L", effect selector " + std::to_wstring(f.data[2]) +
                L", followed by " + std::to_wstring(f.size - 3) + L" consecutive levels.\r\n";
        if (f.domain == L"node" && f.command >= 0x80 && f.command <= 0xbf)
            text += L"This frame: index-list flag=" + std::to_wstring((f.command & 0x20) != 0) + L", level mode=" +
                std::to_wstring(f.command & 3) + L", fade mode bits=" + std::to_wstring(f.command & 0x1c) +
                L". Captured/current target lists below show the accepted interpretation.\r\n";
        if (f.domain == L"node" && f.command == 0xf0 && f.size)
            text += L"This frame: " + std::wstring(f.data[0] == 0x10 ? L"clear addressed block" : f.data[0] == 0x11 ? L"clear all blocks" :
                f.data[0] == 0x20 ? L"block addressed slot" : f.data[0] == 0x22 ? L"preserve traffic block state" : L"unassigned traffic-control subcommand") + L".\r\n";
    }
    const auto noop = noopLabel(p);
    text += L"Effect assessment: " + (noop.empty() ? std::wstring(L"No no-op claim. Empty output can be a query, configuration, filtering, or unknown behavior.") :
        noop + L". This describes Kiki's modeled effects, not a verified hardware no-op.") + L"\r\n";
    return text + L"Evidence: " + k.evidence + L"\r\n";
}

void noteRepeatedTargets(PacketComparison *p, TargetLevels *captured, TargetLevels *current) {
    const auto unchanged = [](const auto &events, const auto &levels) {
        return !events.empty() && std::all_of(events.begin(), events.end(), [&](const Event &e) {
            const auto found = levels.find({e.slot,e.index});
            return e.kind == 1 && e.fadeKnown && e.fade == 0 && e.fadeTime == 0 &&
                found != levels.end() && found->second == e.level;
        });
    };
    p->repeatedTargets = p->stage == L"output" && p->domain == L"node" &&
        (p->command == 0x72 || (p->command == 0x4c && p->payload.size() == 2)) &&
        p->stateComplete && p->capturedComplete && p->currentAvailable && !p->truncated && !p->malformed &&
        unchanged(p->captured, *captured) && unchanged(p->current, *current);
    if (!p->stateComplete) { captured->clear(); current->clear(); }
    const auto apply = [](const auto &events, auto *levels) {
        for (const auto &e : events) if (e.kind == 1) {
            // A repeated destination after a fade can interrupt an animation.
            if (e.fadeKnown && e.fade == 0 && e.fadeTime == 0)
                (*levels)[{e.slot,e.index}] = e.level;
            else levels->erase({e.slot,e.index});
        }
    };
    apply(p->captured, captured);
    if (p->currentAvailable) apply(p->current, current);
}

std::vector<std::size_t> visibleCommands(const Comparison &c, TrafficFilter filter) {
    std::vector<std::size_t> rows;
    rows.reserve(c.packets.size());
    for (std::size_t i = 0; i < c.packets.size(); ++i)
        if (matchesTrafficFilter(c.packets[i], filter)) rows.push_back(i);
    return rows;
}
std::size_t nextVisibleCursor(const std::vector<std::size_t> &rows, std::size_t cursor, std::size_t total) {
    auto next = std::lower_bound(rows.begin(), rows.end(), cursor);
    return next == rows.end() ? total : *next + 1;
}
std::size_t previousVisibleCursor(const std::vector<std::size_t> &rows, std::size_t cursor) {
    auto previous = std::lower_bound(rows.begin(), rows.end(), cursor ? cursor - 1 : 0);
    return previous == rows.begin() ? 0 : *--previous + 1;
}
std::size_t commandTopRow(std::size_t row, std::size_t total, std::size_t page) {
    page = std::max<std::size_t>(1, page);
    const auto above = page / 3;
    return std::min(row > above ? row - above : 0, total > page ? total - page : 0);
}
std::size_t commandPageSize(std::size_t start, std::size_t total) {
    return start < total ? std::min(kCommandPageLimit, total - start) : 0;
}
std::size_t commandPageForRow(std::size_t row, std::size_t start, std::size_t total) {
    if (!total) return 0;
    row = std::min(row, total - 1);
    const auto end = start + commandPageSize(start, total);
    if (row >= start && row < end && (end == total || end - row > kCommandPageLimit / 3))
        return start;
    return commandTopRow(row, total, kCommandPageLimit);
}
}  // namespace kiki::native::led_replay
