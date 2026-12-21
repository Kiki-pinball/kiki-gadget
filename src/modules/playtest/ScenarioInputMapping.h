#pragma once

#include "ScenarioCatalog.h"
#include <cwchar>
#include <functional>
#include <map>

namespace kiki::native::playtest {

struct SwitchIdentity {
    std::wstring manualId;
    std::wstring name;
};

inline bool visitSwitchInputs(std::vector<Step> &steps,
                              const std::function<bool(std::wstring &)> &visit) {
    const auto path = [&](std::vector<TimedSwitch> &switches) {
        for (auto &item : switches)
            if (!visit(item.manualId)) return false;
        return true;
    };
    for (auto &step : steps) {
        if (!step.manualId.empty() && !visit(step.manualId)) return false;
        if (!path(step.sequenceSwitches)) return false;
        for (auto &edge : step.switchTimeline)
            if (!visit(edge.manualId)) return false;
        for (auto &choice : step.displayChoices)
            if (!path(choice.switches)) return false;
        for (auto &choice : step.outputChoices)
            if (!path(choice.switches)) return false;
    }
    return true;
}

// Resolve the entire route before sending any input, including branches not yet
// selected. Explicit manual IDs win; names must identify exactly one switch.
inline bool mapSwitchInputs(std::vector<Step> &steps,
                            const std::vector<SwitchIdentity> &inventory,
                            std::wstring *error) {
    std::map<std::wstring, std::wstring> resolved;
    return visitSwitchInputs(steps, [&](std::wstring &identity) {
        if (const auto found = resolved.find(identity); found != resolved.end()) {
            identity = found->second;
            return true;
        }
        const auto same = [](const std::wstring &a, const std::wstring &b) {
            return _wcsicmp(a.c_str(), b.c_str()) == 0;
        };
        const auto original = identity;
        const auto lookup = identity.rfind(L"manual:", 0) == 0
            ? identity.substr(7) : identity;
        std::wstring matched;
        for (const auto &candidate : inventory)
            if (same(candidate.manualId, lookup)) {
                matched = candidate.manualId;
                break;
            }
        if (matched.empty()) {
            for (const auto &candidate : inventory) {
                if (candidate.name.empty() || !same(candidate.name, lookup)) continue;
                if (!matched.empty() && matched != candidate.manualId) {
                    if (error) *error = L"Switch '" + original +
                        L"' is ambiguous in this game. Use its ID from Switch Reference. No inputs were sent.";
                    return false;
                }
                matched = candidate.manualId;
            }
        }
        if (matched.empty()) {
            if (error) *error = L"Switch '" + original +
                L"' is not in this game's switch list. Check Switch Reference or create a new template. No inputs were sent.";
            return false;
        }
        resolved[original] = matched;
        identity = matched;
        return true;
    });
}

}  // namespace kiki::native::playtest
