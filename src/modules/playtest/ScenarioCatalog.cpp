#include "ScenarioCatalogDetail.h"

#include "../../platform/windows/PortableEnvironment.h"
#include "../game_import/archive/zip/Zip.h"

#include <windows.h>

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::playtest {

using namespace detail;


namespace detail {

Scenario builtInScenario() {
    Scenario scenario;
    scenario.id = L"cabinet-start-smoke";
    scenario.name = L"Cabinet start smoke";
    scenario.description =
        L"Sends named cabinet inputs. Completion confirms input delivery only, not that a game started.";
    scenario.source = L"Built into Kiki";
    scenario.builtIn = true;
    Action action;
    action.name = L"Coin and Start";
    action.description =
        L"Waits for boot, inserts a coin, then presses Start. On Free Play the "
        L"coin pulse is harmless.";
    action.steps = {
        {StepKind::Wait, {}, 8000, 0, false, {}},
        {StepKind::Pulse, L"Left Coin", 120, 350, false, {}},
        {StepKind::Pulse, L"Start Button", 120, 0, false, {}}};
    scenario.actions.push_back(std::move(action));
    return scenario;
}

bool loadEmbeddedManifest(std::vector<Scenario> *scenarios,
                          std::wstring *error) {
    struct EmbeddedCatalog {
        std::vector<Scenario> scenarios;
        std::wstring error;
        bool loaded = false;
    };
    // Immutable built-in data is decompressed and parsed once. Profile filtering
    // and editable table-local scenarios still happen on each catalog request.
    static const EmbeddedCatalog catalog = [] {
        EmbeddedCatalog result;
        HMODULE module = GetModuleHandleW(nullptr);
        HRSRC resource = FindResourceW(
            module, MAKEINTRESOURCEW(301), MAKEINTRESOURCEW(10));
        if (!resource) return result;
        HGLOBAL loaded = LoadResource(module, resource);
        const void *data = loaded ? LockResource(loaded) : nullptr;
        const DWORD size = loaded ? SizeofResource(module, resource) : 0;
        if (!data || !size) {
            result.error = L"Cannot read the embedded scenario catalog.";
            return result;
        }
        std::string manifest;
        result.loaded = zip::readSingleMember(
            {static_cast<const char *>(data), size}, "scenario_manifest.json",
            32 * 1024 * 1024, &manifest, &result.error) &&
            parseManifest(manifest, &result.scenarios, &result.error);
        return result;
    }();
    if (error) *error = catalog.error;
    if (!catalog.loaded || !scenarios) return false;
    *scenarios = catalog.scenarios;
    return true;
}

}  // namespace detail

bool parse(std::string_view bytes, const std::wstring &source,
           Scenario *scenario, std::wstring *error) {
    if (!scenario) return false;
    Value root;
    std::string parseError;
    if (!json::parse(bytes, &root, &parseError, 64 * 1024 * 1024) ||
        !root.isObject()) {
        if (error) *error = L"Invalid playtest JSON: " + wide(parseError);
        return false;
    }
    if (fieldString(root, "schema") != L"kiki-playtest/v1") {
        if (error) *error = L"Playtest schema must be kiki-playtest/v1.";
        return false;
    }
    Scenario parsed;
    parsed.id = fieldString(root, "id");
    parsed.name = fieldString(root, "name");
    parsed.description = fieldString(root, "description");
    parsed.source = source;
    if (parsed.id.empty()) parsed.id = fs::path(source).stem().wstring();
    if (parsed.name.empty()) parsed.name = parsed.id;
    if (const Value *profiles = root.find("profiles")) {
        if (!profiles->isArray()) {
            if (error) *error = L"Playtest profiles must be an array.";
            return false;
        }
        for (const Value &profile : profiles->array())
            if (profile.isString()) parsed.profiles.push_back(wide(profile.string()));
    }
    const Value *actions = root.find("actions");
    if (!actions || !actions->isArray() || actions->array().empty()) {
        if (error) *error = L"Playtest needs at least one action.";
        return false;
    }
    for (const Value &item : actions->array()) {
        if (!item.isObject()) {
            if (error) *error = L"Every playtest action must be a JSON object.";
            return false;
        }
        Action action;
        action.name = fieldString(item, "name");
        action.description = fieldString(item, "description");
        if (action.name.empty()) action.name = L"Full route";
        if (!parseSteps(item.find("steps"), &action.steps, error)) return false;
        parsed.actions.push_back(std::move(action));
    }
    *scenario = std::move(parsed);
    if (error) error->clear();
    return true;
}

bool parseManifest(std::string_view bytes, std::vector<Scenario> *scenarios,
                   std::wstring *error) {
    if (!scenarios) return false;
    scenarios->clear();
    Value root;
    std::string parseError;
    if (!json::parse(bytes, &root, &parseError, 32 * 1024 * 1024) ||
        !root.isObject()) {
        if (error) *error = L"Invalid scenario manifest: " + wide(parseError);
        return false;
    }
    if (fieldString(root, "schema") != L"kiki-playtest-manifest/v1") {
        if (error) *error = L"Unsupported scenario manifest schema.";
        return false;
    }
    const Value *items = root.find("scenarios");
    if (!items || !items->isArray()) {
        if (error) *error = L"Scenario manifest needs a scenarios array.";
        return false;
    }
    for (const Value &item : items->array()) {
        if (!item.isObject()) {
            if (error) *error = L"Every manifest scenario must be an object.";
            return false;
        }
        Scenario scenario;
        scenario.id = fieldString(item, "id");
        scenario.name = fieldString(item, "name");
        scenario.description = fieldString(item, "description");
        scenario.source = fieldString(item, "source");
        scenario.builtIn = true;
        if (scenario.id.empty() || scenario.name.empty() ||
            !parseStringArray(item.find("profiles"), &scenario.profiles,
                              L"Manifest profiles must be an array of strings.",
                              error))
            return false;
        const Value *actions = item.find("actions");
        if (!actions || !actions->isArray() || actions->array().empty()) {
            if (error) *error = L"Every manifest scenario needs actions.";
            return false;
        }
        for (const Value &itemAction : actions->array()) {
            if (!itemAction.isObject()) return false;
            Action action;
            if (const Value *preserve = itemAction.find("preserve_switches_on_success")) {
                if (!preserve->isBoolean()) return false;
                action.preserveSwitchesOnSuccess = preserve->boolean();
            }
            action.name = fieldString(itemAction, "name");
            action.description = fieldString(itemAction, "description");
            if (const Value *local = itemAction.find("requires_local_lighting")) {
                if (!local->isBoolean()) {
                    if (error) *error = L"Local lighting requirement must be boolean.";
                    return false;
                }
                action.requiresLocalLighting = local->boolean();
            }
            if (itemAction.find("required_coils") &&
                !parseStringArray(itemAction.find("required_coils"), &action.requiredCoils,
                                  L"Required coils must be an array of names.", error))
                return false;
            if (action.name.empty() ||
                !parseManifestEvents(itemAction.find("events"),
                                     &action.commands, error))
                return false;
            appendManifestSteps(&action);
            scenario.actions.push_back(std::move(action));
        }
        scenarios->push_back(std::move(scenario));
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::playtest
