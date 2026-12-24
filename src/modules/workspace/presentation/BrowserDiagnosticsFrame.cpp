#include "BrowserDiagnosticsFrame.h"
#include "ManualReference.h"
#include "core/Json.h"

namespace kiki::native::browser_diagnostics {
namespace {
using V = json::Value;
template <class T> V number(T value) { return V(json::Number{std::to_string(value)}); }
V text(const std::wstring &value) { return V(utf8(value)); }
const char *tableName(manual_reference::Table table) {
    switch (table) {
        case manual_reference::Table::Switch: return "switch";
        case manual_reference::Table::Light: return "light";
        case manual_reference::Table::Motor: return "motor";
        default: return "driver";
    }
}
}

std::string encode(const Frame &frame) {
    V::Array inventory, switches;
    V::Object sections;
    const auto rows = [&](const auto &source, manual_reference::Family family) {
        V::Array values;
        for (const auto &row : source) {
            const auto *activity = frame.activity.find(row.key);
            const auto table = manual_reference::tableFor(family, row.kind, row.address);
            inventory.emplace_back(V::Object{
                {"key", text(row.key)}, {"id", text(row.manualId.empty() ? row.key : row.manualId)},
                {"address", text(row.address)}, {"slot", number(row.slot)}, {"index", number(row.index)},
                {"type", text(row.kind)}, {"table", V(std::string(tableName(table)))},
                {"name", text(row.name)}, {"active", V(row.active)}, {"value", number(row.value)},
                {"stateKnown", V(frame.devices.connected && row.stateKnown)},
                {"activitySupported", V(device_activity::Tracker::supported(row.key))},
                {"count", number(activity ? activity->count : 0)},
                {"lastFiredMs", number(activity && activity->fired ? activity->lastMs : 0)},
                {"recent", V(frame.devices.connected && frame.activity.recent(row.key, frame.now))},
                {"durationMs", activity && activity->fired && activity->durationKnown ? number(activity->durationMs) : V()},
                {"power", activity && activity->fired && activity->powerKnown ? number(activity->power) : V()}});
            if (row.stateKnown && !row.manualId.empty())
                values.emplace_back(V::Object{{"id", text(row.manualId)}, {"address", text(row.address)},
                    {"value", number(row.value)}, {"active", V(row.active)}});
        }
        return V(std::move(values));
    };
    sections.emplace("drivers", rows(frame.devices.drivers, manual_reference::Family::Driver));
    sections.emplace("switches", rows(frame.devices.switches, manual_reference::Family::Switch));
    sections.emplace("lamps", rows(frame.devices.lamps, manual_reference::Family::Lamp));
    sections.emplace("servos", rows(frame.devices.servos, manual_reference::Family::Servo));
    V::Array visibleSwitches;
    for (const auto &row : frame.switches) {
        const auto binding = frame.bindings.find(row.manualId);
        switches.emplace_back(V::Object{{"id", text(row.manualId)}, {"address", text(row.address)},
            {"name", text(row.name)}, {"requested", V(row.desiredClosed || frame.held.count(row.manualId) != 0)},
            {"visible", V(row.visibleClosed)}, {"stateKnown", V(frame.devices.connected && row.stateKnown)},
            {"binding", text(binding == frame.bindings.end() ? L"" : binding->second)}});
        if (row.stateKnown && !row.manualId.empty())
            visibleSwitches.emplace_back(V::Object{{"id", text(row.manualId)}, {"address", text(row.address)},
                {"value", number(row.visibleClosed ? 1 : 0)}, {"active", V(row.visibleClosed)}});
    }
    sections["switches"] = V(std::move(visibleSwitches));
    if (!frame.matchingGame) { inventory.clear(); switches.clear(); }
    V replay;
    json::parse(frame.replay, &replay);
    return json::encode(V(V::Object{
        {"connected", V(frame.devices.connected)}, {"profile", text(frame.devices.profile)},
        {"status", text(frame.devices.status)}, {"devices", V(std::move(sections))}, {"replay", std::move(replay)},
        {"inventory", V(V::Object{{"token", V(frame.token)}, {"gameId", V(frame.gameId)}, {"view", V(frame.view)},
            {"connected", V(frame.devices.connected && frame.matchingGame)}, {"status", text(frame.inventoryStatus)},
            {"incomplete", V(frame.activity.incomplete())}, {"healthKnown", V(frame.devices.deviceHealthKnown)},
            {"nowMs", number(frame.now)}, {"rows", V(std::move(inventory))}})},
        {"switchControl", V(V::Object{{"token", V(frame.token)}, {"gameId", V(frame.gameId)}, {"view", V(frame.view)},
            {"connected", V(frame.devices.connected && frame.matchingGame)},
            {"controllable", V(frame.controllable && frame.devices.connected && frame.matchingGame)},
            {"historyVisible", V(frame.historyVisible)}, {"remote", V(frame.remote)}, {"ownsInput", V(frame.devices.ownsSwitchInput)},
            {"status", text(frame.switchStatus)}, {"rows", V(std::move(switches))}})}}), 0);
}

}  // namespace kiki::native::browser_diagnostics
