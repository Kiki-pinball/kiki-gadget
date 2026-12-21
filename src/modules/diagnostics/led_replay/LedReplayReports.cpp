#include "LedReplayReports.h"
#include "ProtocolKnowledge.h"
#include <sstream>
#include <tuple>

namespace kiki::native::led_replay {
std::wstring lampStateReport(const Playback &playback, const std::vector<LampInfo> &inventory) {
    std::map<std::pair<int,int>, std::wstring> addresses;
    for (const auto &lamp : inventory)
        addresses[{lamp.slot,lamp.index}] += lamp.manualId + L" " + lamp.name + L" ";
    for (bool current : {false,true})
        for (const auto &[address,level] : playback.levels(current)) {
            (void)level;
            addresses.try_emplace(address, L"Not in selected profile inventory");
        }
    std::wostringstream out;
    out << L"Lamp states at " << playback.offset() << L" ms, after record " << playback.cursor()
        << L"\r\nAll " << addresses.size() << L" inventory/observed addresses, including lamps without playfield positions."
        << L"\r\nSnapshot refreshes when paused, stepped or scrubbed."
        << L"\r\nTarget = recorded level; model = Kiki's linear 16 ms/count fade."
        << L"\r\nUnknown states use target fallback in the playfield; unseen lamps have no verified level."
        << L"\r\nThese are software states, not measured physical brightness.\r\n";
    for (const auto &[address,name] : addresses) {
        const auto [slot,index] = address;
        out << L"\r\nSlot " << slot << L" / index " << index << L"  " << name << L"\r\n";
        for (bool current : {false,true}) {
            out << (current ? L"  Current:  " : L"  Captured: ");
            const auto *t = playback.transition(current, slot, index);
            if (!t) { out << L"unobserved\r\n"; continue; }
            out << L"target=" << t->target << L"  ";
            if (t->known(playback.offset())) out << L"model=" << t->level(playback.offset());
            else out << L"model unknown (target fallback)";
            if (!t->metadataKnown) out << L"; fade metadata absent";
            else if (!t->timingKnown) out << L"; timing/state unavailable";
            else if (t->duration && playback.offset() >= t->at && playback.offset() - t->at < t->duration)
                out << L"; " << (t->startKnown ? std::to_wstring(t->start) : L"?") << L" -> " << t->target << L", " << t->duration
                    << L" ms" << (t->startKnown ? L"" : L"; start unknown");
            else out << L"; settled target";
            if (t->metadataKnown) out << L"; fade=" << t->fade << L" count=" << t->count;
            out << L"\r\n";
        }
    }
    return out.str();
}
std::wstring coverageReport(const Comparison &comparison) {
    using Key = std::tuple<std::wstring,std::wstring,std::wstring,int>;
    struct Counts { std::size_t first=0, records=0, captured=0, current=0, incomplete=0, noops=0; };
    std::map<Key,Counts> groups;
    for (std::size_t i = 0; i < comparison.packets.size(); ++i) {
        const auto &p = comparison.packets[i];
        auto &g = groups[{p.platform,p.domain,p.stage,p.command}];
        if (!g.records++) g.first = i;
        g.captured += p.captured.size();
        if (p.currentAvailable) g.current += p.current.size();
        g.incomplete += p.malformed || p.truncated || !p.stateComplete ||
            (p.stage == L"output" && (!p.capturedComplete || !p.currentAvailable));
        g.noops += !noopLabel(p).empty();
    }
    std::wostringstream out;
    out << L"Command coverage: " << comparison.packets.size() << L" records, " << groups.size() << L" groups."
        << L"\r\nIncludes all recorded traffic regardless of the row filter."
        << L"\r\nRequests, responses and outputs are separate observations, not separate physical operations."
        << (comparison.transportRecords ? L"\r\nTransport records present; completeness is not guaranteed." :
            L"\r\nLED outputs only: missing transport commands cannot be reconstructed.")
        << L"\r\nModel: accepted lamp targets + known Kiki fade metadata."
        << L"\r\n0xC0 animation and 0xC1-0xCF effects remain unmodeled."
        << L"\r\nNo output does not prove a no-op. Unknown commands remain visible with their raw bytes in Frame details.\r\n";
    for (const auto &[key,g] : groups) {
        const auto &p = comparison.packets[g.first];
        const auto &k = protocolKnowledge(p);
        out << L"\r\n" << commandSummary(p,g.first) << L"\r\n"
            << (p.platform.empty() ? L"Unrecorded generation" : p.platform) << L" / " << p.domain << L" / " << p.stage
            << L"\r\nRecords=" << g.records << L"  captured events=" << g.captured << L"  current events=" << g.current
            << L"\r\nIncomplete state/records=" << g.incomplete << L"  no-op assessments=" << g.noops
            << L"\r\nFirst record=" << g.first+1 << L"  source line=" << p.lineNumber
            << L"\r\n" << k.meaning << L"\r\n";
        for (std::size_t gen = 0; gen < k.implementation.size(); ++gen) out << L"Spike " << gen+1 << L": " << k.implementation[gen] << L"\r\n";
        out << L"Evidence: " << k.evidence << L"\r\n";
    }
    return out.str();
}
}
