#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "WorkbenchDetail.h"
#include "modules/game_import/archive/rom_set/RomEdition.h"
#include "ToolkitPlacement.h"
#include "LegacySettings.h"

#include "modules/game_import/relink/Relink.h"
#include "modules/game_library/stern/SternReleaseCatalog.h"
#include "../../../core/SignedUpdateContract.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <map>
#include <sstream>
#include <tuple>
#include <cwchar>
#include <vector>

namespace fs = std::filesystem;

namespace kiki::native::workbench {

using namespace detail;

namespace {

// Keep all per-table collections aligned for large cabinet libraries while
// bounding reads of corrupt INI counts.
constexpr int maximumLibraryEntries = 10000;

int oldManagedOptionState(const std::wstring &text,
                          const std::vector<std::wstring_view> &names) {
    return legacy::managedOptionState(text, names);
}

std::wstring removeOldManagedOptions(const std::wstring &text) {
    std::vector<std::wstring_view> names{
        L"KIKI_RUNTIME_FLAG_FACTORY_CONFIG_INVALID",
        L"KIKI_RUNTIME_FLAG_SPIKE2_FACTORY_CONFIG_INVALID",
        L"KIKI_RUNTIME_FLAG_QR_READER_DISCONNECTED",
        L"KIKI_RUNTIME_FLAG_SPIKE2_QR_READER_DISCONNECTED",
        L"KIKI_RUNTIME_FLAG_IC_ONLINE",
        L"KIKI_RUNTIME_FLAG_SPIKE2_IC_ONLINE",
        L"KIKI_RUNTIME_FLAG_IC_OFFLINE",
        L"KIKI_RUNTIME_FLAG_SPIKE2_IC_OFFLINE"};
    for (const auto name : legacy::optionNames(legacy::kTopperOption)) names.push_back(name);
    return legacy::withoutOptions(text, names);
}

std::wstring encodeMultilineSetting(const std::wstring &value) {
    std::wstring encoded;
    encoded.reserve(value.size());
    for (size_t index = 0; index < value.size(); ++index) {
        const wchar_t character = value[index];
        if (character == L'\\') encoded += L"\\\\";
        else if (character == L'\r' || character == L'\n') {
            if (character == L'\r' && index + 1 < value.size() &&
                value[index + 1] == L'\n')
                ++index;
            encoded += L"\\n";
        } else encoded += character;
    }
    return encoded;
}

std::wstring decodeMultilineSetting(const std::wstring &value) {
    std::wstring decoded;
    decoded.reserve(value.size());
    for (size_t index = 0; index < value.size(); ++index) {
        if (value[index] != L'\\' || index + 1 >= value.size()) {
            decoded += value[index];
            continue;
        }
        const wchar_t escaped = value[++index];
        if (escaped == L'n') decoded += L"\r\n";
        else if (escaped == L'\\') decoded += L'\\';
        else {
            decoded += L'\\';
            decoded += escaped;
        }
    }
    return decoded;
}

bool removeRetiredSetting(const PortablePaths &paths, const wchar_t *key) {
    // Two distinct defaults distinguish absence from every legal saved value,
    // including an explicitly empty value or one matching the first default.
    if (iniValue(paths, key, L"missing") == L"missing" &&
        iniValue(paths, key, L"").empty()) return true;
    return WritePrivateProfileStringW(L"workbench", key, nullptr,
                                      paths.configFile.c_str()) != FALSE;
}

}  // namespace

bool loadSettings(const PortablePaths &paths, Settings *settings,
                  std::wstring *error) {
    if (!settings) {
        setError(error, L"Workbench settings destination is missing.");
        return false;
    }
    settings->machineSetupStatus = iniValue(paths,L"machine_setup_status");
    if(settings->machineSetupStatus!=L"deferred" && settings->machineSetupStatus!=L"complete") settings->machineSetupStatus.clear();
    settings->machineType = iniValue(paths,L"machine_type");
    if(settings->machineType!=L"desktop" && settings->machineType!=L"cabinet") settings->machineType.clear();
    settings->automaticTableDefaults = iniValue(paths,L"automatic_table_defaults",L"1")!=L"0";
    settings->libraryRoot = iniValue(paths, L"library_root");
    settings->tablesRoot = iniValue(paths, L"tables_root");
    settings->updateFeed = iniValue(paths, L"update_feed");
    settings->showInstallationInfo = iniValue(paths, L"show_installation_info", L"0") == L"1";
    settings->updateNotifications = iniValue(paths, L"update_notifications", L"1") == L"1";
    settings->publisherKeyOverride =
        iniValue(paths, L"publisher_key_override");
    settings->vpxExecutable = iniValue(paths, L"vpx_executable");
    settings->vpmuExecutable = iniValue(paths, L"vpmu_vpx_executable");
    settings->layoutEditorGadgetRoot =
        iniValue(paths, L"layout_editor_gadget_root");

    // Read the library rows as a section. GetPrivateProfileStringW otherwise
    // searches the same INI for every field of every registered game.
    std::vector<wchar_t> section(256 * 1024);
    DWORD length = 0;
    for (;;) {
        length = GetPrivateProfileSectionW(L"workbench", section.data(),
            static_cast<DWORD>(section.size()), paths.configFile.c_str());
        if (length + 2 < section.size()) break;
        if (section.size() >= (1u << 24)) { length = 0; break; }
        section.resize(section.size() * 2);
    }
    std::map<std::wstring, std::wstring> fields;
    for (const wchar_t *row = section.data(); row < section.data() + length; row += std::wcslen(row) + 1) {
        if (const auto *equals = std::wcschr(row, L'='))
            fields.try_emplace(lower(std::wstring(row, equals)), equals + 1);
    }
    const auto field = [&](const std::wstring &key, const wchar_t *fallback = L"") {
        const auto it = fields.find(key);
        if (it == fields.end()) return length ? std::wstring(fallback) : iniValue(paths, key.c_str(), fallback);
        // Let Windows handle quotes, oversized values.
        if (it->second.size() >= 32767 || it->second.find_first_of(L"\"'") == 0)
            return iniValue(paths, key.c_str(), fallback);
        return it->second;
    };
    const auto overrideValue = [&](const std::wstring &key) {
        const auto value = field(key);
        return value == L"0" ? 0 : value == L"1" ? 1 : -1;
    };
    settings->tableDirectories.clear();
    const bool hasExplicitTableRegistry =
        !field(L"table_directory_count").empty();
    const int tableDirectoryCount = std::clamp(
        static_cast<int>(GetPrivateProfileIntW(
            L"workbench", L"table_directory_count", 0,
            paths.configFile.c_str())), 0, maximumLibraryEntries);
    for (int index = 0; index < tableDirectoryCount; ++index) {
        const std::wstring directory = field(L"table_directory_" + std::to_wstring(index));
        if (!directory.empty()) settings->tableDirectories.push_back(directory);
    }
    settings->gameSelections.clear();
    const int gameSelectionCount = std::clamp(
        static_cast<int>(GetPrivateProfileIntW(
            L"workbench", L"game_selection_count", 0,
            paths.configFile.c_str())), 0, maximumLibraryEntries);
    for (int index = 0; index < gameSelectionCount; ++index) {
        const std::wstring prefix = L"game_selection_" +
                                    std::to_wstring(index) + L"_";
        GameSelection selection;
        selection.identity = field(prefix + L"identity");
        selection.libraryDirectory = field(prefix + L"library_directory");
        selection.tableFile = field(prefix + L"table_file");
        selection.ignoredNewerTable = field(prefix + L"ignored_newer_table");
        selection.manualTableSelection = field(prefix + L"manual_table_selection") == L"1";
        selection.romRoot = field(prefix + L"rom_root");
        selection.legacyCpuBackend = field(prefix + L"cpu_backend");
        selection.integrationOverrideFile = field(prefix + L"integration_file");
        selection.integrationOverride = field(prefix + L"integration");
        selection.pinMameRomName = field(prefix + L"pinmame_rom_name");
        selection.detectedFile = field(prefix + L"detected_file");
        selection.detectedIntegration = field(prefix + L"detected_integration");
        selection.detectedIntegrationRevision = field(prefix + L"detected_integration_revision");
        selection.detectedRomRequirement = field(prefix + L"detected_rom_requirement");
        selection.detectedRomName = field(prefix + L"detected_rom_name");
        selection.detectedRomCandidates = field(prefix + L"detected_rom_candidates");
        const auto readPreferences = [&](const std::wstring &key, RomPreferences &prefs) {
            const auto startupMessages = field(key + L"show_startup_messages");
            if (startupMessages == L"0" || startupMessages == L"1")
                prefs.showStartupMessages = startupMessages == L"1";
            prefs.runtimeOverrides.factoryConfigInvalid = overrideValue(key + L"factory_config_invalid");
            prefs.runtimeOverrides.qrReaderDisconnected = overrideValue(key + L"qr_reader_disconnected");
            prefs.runtimeOverrides.insiderConnected = overrideValue(key + L"insider_connected");
            prefs.runtimeOverrides.topper = overrideValue(key + L"topper");
            prefs.runtimeOverrides.spike2Serialized = overrideValue(key + L"spike2_serialized");
            prefs.runtimeOverrides.spike2DirectVideo = overrideValue(key + L"spike2_direct_video");
            prefs.topperSource = field(key + L"topper_source");
        };
        readPreferences(prefix, selection.stock);
        selection.activeEdition = rom_set::editionName(selection.romRoot);
        const auto count = field(prefix + L"edition_count");
        for (int n = 0, size = std::clamp(_wtoi(count.c_str()), 0, maximumLibraryEntries); n < size; ++n) {
            const auto key = prefix + L"edition_" + std::to_wstring(n) + L"_";
            const auto name = field(key + L"name");
            if (!name.empty()) readPreferences(key, selection.editions[name]);
        }
        if (!selection.identity.empty())
            settings->gameSelections.push_back(std::move(selection));
    }
    settings->dashboardPreferences.clear();
    const int dashboardPreferenceCount = std::clamp(
        static_cast<int>(GetPrivateProfileIntW(
            L"workbench", L"dashboard_preference_count", 0,
            paths.configFile.c_str())), 0, maximumLibraryEntries);
    for (int index = 0; index < dashboardPreferenceCount; ++index) {
        const std::wstring prefix = L"dashboard_preference_" +
                                    std::to_wstring(index) + L"_";
        kiki::launchpad::dashboard::ItemPreference preference;
        preference.directory = field(prefix + L"directory");
        preference.displayName = field(prefix + L"display_name");
        preference.artworkPath = field(prefix + L"artwork_path");
        preference.updateNotifications = field(prefix + L"update_notifications", L"1") == L"1";
        preference.favorite = field(prefix + L"favorite", L"0") == L"1";
        if (!preference.directory.empty())
            settings->dashboardPreferences.push_back(std::move(preference));
    }
    if (!hasExplicitTableRegistry) {
        // Older builds remembered explicit table-file choices but rebuilt the
        // gallery by scanning the whole Tables folder. Preserve only those
        // choices during the one-time move to an explicit library. The
        // retired per-game keys ("<game>_table_file") are read here once and
        // never written again.
        for (const std::wstring &key : legacy::legacyTableFileKeys(paths.configFile)) {
            const std::wstring tableFile = iniValue(paths, key.c_str());
            if (!tableFile.empty())
                addTableDirectory(settings,
                                  fs::path(tableFile).parent_path().wstring());
        }
        for (const GameSelection &selection : settings->gameSelections) {
            if (!selection.tableFile.empty())
                addTableDirectory(
                    settings,
                    fs::path(selection.tableFile).parent_path().wstring());
        }
    }
    settings->romPresentation = iniValue(paths, L"rom_presentation", L"resizable");
    settings->romWidth = std::max(320, static_cast<int>(GetPrivateProfileIntW(
        L"workbench", L"rom_width", 1280, paths.configFile.c_str())));
    settings->romHeight = std::max(200, static_cast<int>(GetPrivateProfileIntW(
        L"workbench", L"rom_height", 720, paths.configFile.c_str())));
    settings->runtimeOptions =
        decodeMultilineSetting(iniValue(paths, L"runtime_options"));
    const std::wstring savedInsiderConnected =
        iniValue(paths, L"insider_connected_enabled");
    if (!savedInsiderConnected.empty()) {
        settings->insiderConnectedEnabled = savedInsiderConnected == L"1";
    } else {
        const int online = oldManagedOptionState(
            settings->runtimeOptions,
            {L"KIKI_RUNTIME_FLAG_IC_ONLINE",
             L"KIKI_RUNTIME_FLAG_SPIKE2_IC_ONLINE"});
        const int offline = oldManagedOptionState(
            settings->runtimeOptions,
            {L"KIKI_RUNTIME_FLAG_IC_OFFLINE",
             L"KIKI_RUNTIME_FLAG_SPIKE2_IC_OFFLINE"});
        settings->insiderConnectedEnabled =
            online >= 0 ? online != 0 : offline >= 0 ? offline == 0 : false;
    }
    const std::wstring savedTopper = iniValue(paths, L"topper_enabled");
    settings->topperEnabled = savedTopper.empty()
        ? oldManagedOptionState(
              settings->runtimeOptions,
              legacy::optionNames(legacy::kTopperOption)) == 1
        : savedTopper == L"1";
    /* These choices now have dedicated controls. Remove old managed entries
     * once while preserving every unrelated advanced option verbatim. */
    settings->runtimeOptions =
        removeOldManagedOptions(settings->runtimeOptions);
    settings->protectEditorRomSaves = iniValue(paths, L"protect_editor_rom_saves", L"0") == L"1";
    settings->vpxEditorLaunch =
        iniValue(paths, L"vpx_editor_launch", L"0") == L"1";
    settings->rememberRomPlacement =
        iniValue(paths, L"remember_rom_placement", L"1") == L"1";
    settings->toolkitAlwaysOnTop =
        iniValue(paths, L"toolkit_always_on_top", L"1") == L"1";
    settings->toolkitCollapsed = toolkitCollapsed(paths);
    settings->autoOpenToolkit = iniValue(paths, L"auto_open_toolkit", L"1") != L"0";
    settings->showFps = iniValue(paths, L"show_fps", L"1") == L"1";
    settings->switchView = iniValue(paths, L"switch_view", L"list");
    if (settings->switchView != L"list" &&
        settings->switchView != L"layout")
        settings->switchView = L"list";
    const int gallerySize = _wtoi(iniValue(paths, L"gallery_card_size", L"0").c_str());
    settings->galleryCardSize = gallerySize <= 0 ? 0 : std::clamp(gallerySize, 64, 256);
    settings->launchpadPalette =
        iniValue(paths, L"launchpad_palette", L"purple");
    if (settings->launchpadPalette != L"purple" &&
        settings->launchpadPalette != L"gold" &&
        settings->launchpadPalette != L"teal" &&
        settings->launchpadPalette != L"blue" &&
        settings->launchpadPalette != L"rose")
        settings->launchpadPalette = L"purple";
    settings->loginHotkey = iniValue(paths, L"login_hotkey", L"6");
    const bool namedBindings = iniValue(paths, L"binding_schema_v2") == L"1";
    const auto oldDisplay = iniValue(paths, L"display_toggle_monitor");
    for (size_t index = 0; index < settings->inputBindings.size(); ++index) {
        const std::wstring prefix = namedBindings ? L"binding_v2_" + std::wstring(bindings::kActionIds[index]) + L"_" :
            L"binding_" + std::to_wstring(index) + L"_";
        auto &binding = settings->inputBindings[index];
        binding.keyboard = iniValue(paths, (prefix + L"keyboard").c_str());
        binding.gamepad = iniValue(paths, (prefix + L"gamepad").c_str());
        binding.playerId = iniValue(paths, (prefix + L"player").c_str());
        binding.display = display_action::defaultForBinding(index);
        if (namedBindings) {
            auto &action = binding.display;
            action.behavior = display_action::parseBehavior(iniValue(paths, (prefix + L"behavior").c_str()));
            action.monitorPath = iniValue(paths, (prefix + L"monitor").c_str());
            action.monitorName = iniValue(paths, (prefix + L"monitor_name").c_str());
            action.first = static_cast<int>(GetPrivateProfileIntW(L"workbench", (prefix + L"first").c_str(),
                action.first, paths.configFile.c_str()));
            action.second = static_cast<int>(GetPrivateProfileIntW(L"workbench", (prefix + L"second").c_str(),
                action.second, paths.configFile.c_str()));
        } else if (index >= 6) binding.display.monitorPath = oldDisplay;
    }
    settings->viewerPlayerUuid = utf8(iniValue(paths, L"viewer_player_uuid"));
    settings->loginScannerPort = iniValue(paths, L"login_scanner_port");
    settings->loginScannerBaud = static_cast<unsigned>(std::max(300,
        static_cast<int>(GetPrivateProfileIntW(
            L"workbench", L"login_scanner_baud", 9600,
            paths.configFile.c_str()))));
    settings->minimizePreference =
        iniValue(paths, L"minimize_preference", L"");
    settings->notifications.launchNotes = iniValue(paths, L"notify_launch_notes", L"1") != L"0";
    settings->notifications.hidden.clear();
    const auto hiddenCount = std::clamp(GetPrivateProfileIntW(L"workbench", L"notification_hidden_count", 0,
        paths.configFile.c_str()), 0u, 128u);
    for (unsigned index = 0; index < hiddenCount; ++index)
        settings->notifications.hide(iniValue(paths, (L"notification_hidden_" + std::to_wstring(index)).c_str()));
    settings->closeToTray = iniValue(paths, L"close_to_tray", L"0") == L"1";
    settings->displayToggleMonitor = iniValue(paths, L"display_toggle_monitor", L"");
    settings->companionFileMode = companion_files::storedMode(
        companion_files::parseMode(iniValue(paths, L"companion_file_mode_v2")));
    settings->companionFolderPreferences.clear();
    settings->companionOverridePolicy = iniValue(paths, L"companion_override_policy", L"ask");
    if (settings->companionOverridePolicy != L"shared" && settings->companionOverridePolicy != L"individual")
        settings->companionOverridePolicy = L"ask";
    settings->acknowledgedCompanionOverrides.clear();
    const int overrideCount = std::clamp(static_cast<int>(GetPrivateProfileIntW(
        L"workbench", L"companion_override_count", 0, paths.configFile.c_str())), 0, maximumLibraryEntries);
    for (int index = 0; index < overrideCount; ++index) {
        const auto key = iniValue(paths, (L"companion_override_" + std::to_wstring(index)).c_str());
        if (!key.empty()) settings->acknowledgedCompanionOverrides.push_back(key);
    }
    const int companionCount = std::clamp(static_cast<int>(GetPrivateProfileIntW(
        L"workbench", L"companion_folder_count_v2", 0, paths.configFile.c_str())), 0, maximumLibraryEntries);
    for (int index = 0; index < companionCount; ++index) {
        const auto prefix = L"companion_folder_v2_" + std::to_wstring(index) + L"_";
        auto directory = iniValue(paths, (prefix + L"directory").c_str());
        if (!directory.empty()) settings->companionFolderPreferences.push_back({directory,
            companion_files::parseMode(iniValue(paths, (prefix + L"mode").c_str()))});
    }
    settings->tableFilenamePreference = iniValue(paths, L"table_filename_preference", L"never");
    if (settings->tableFilenamePreference != L"ask" && settings->tableFilenamePreference != L"always")
        settings->tableFilenamePreference = L"never";
    settings->newerTablePreference = iniValue(paths, L"newer_table_preference", L"");
    if (settings->newerTablePreference != L"always" && settings->newerTablePreference != L"never")
        settings->newerTablePreference.clear();
    if (error) error->clear();
    return true;
}

bool saveRomPresentation(const PortablePaths &paths, const Settings &settings,
                         std::wstring *error) {
    // Run ROM reads just these controls. Keep its cost independent of library size.
    return writeIni(paths, L"rom_presentation", settings.romPresentation, error) &&
           writeIni(paths, L"rom_width", std::to_wstring(settings.romWidth), error) &&
           writeIni(paths, L"rom_height", std::to_wstring(settings.romHeight), error);
}

bool saveSettings(const PortablePaths &paths, const Settings &settings,
                  std::wstring *error) {
    if (!writeIni(paths, L"notify_launch_notes", settings.notifications.launchNotes ? L"1" : L"0", error) ||
        !writeIni(paths, L"notification_hidden_count", std::to_wstring(settings.notifications.hidden.size()), error)) return false;
    for (size_t index = 0; index < settings.notifications.hidden.size(); ++index)
        if (!writeIni(paths, (L"notification_hidden_" + std::to_wstring(index)).c_str(),
                      settings.notifications.hidden[index], error)) return false;
    if (!writeIni(paths, L"companion_file_mode_v2", settings.companionFileMode, error) ||
        !writeIni(paths, L"companion_override_policy", settings.companionOverridePolicy, error) ||
        !writeIni(paths, L"companion_override_count", std::to_wstring(settings.acknowledgedCompanionOverrides.size()), error) ||
        !writeIni(paths, L"companion_folder_count_v2",
            std::to_wstring(settings.companionFolderPreferences.size()), error)) return false;
    for (size_t index = 0; index < settings.acknowledgedCompanionOverrides.size(); ++index)
        if (!writeIni(paths, (L"companion_override_" + std::to_wstring(index)).c_str(),
                      settings.acknowledgedCompanionOverrides[index], error)) return false;
    for (size_t index = 0; index < settings.companionFolderPreferences.size(); ++index) {
        const auto prefix = L"companion_folder_v2_" + std::to_wstring(index) + L"_";
        const auto &preference = settings.companionFolderPreferences[index];
        if (!writeIni(paths, (prefix + L"directory").c_str(), preference.directory, error) ||
            !writeIni(paths, (prefix + L"mode").c_str(),
                companion_files::storedMode(preference.mode), error)) return false;
    }
    for (size_t index = 0; index < settings.inputBindings.size(); ++index) {
        const std::wstring prefix = L"binding_v2_" + std::wstring(bindings::kActionIds[index]) + L"_";
        const auto &binding = settings.inputBindings[index];
        const auto &action = binding.display;
        if (!writeIni(paths, (prefix + L"keyboard").c_str(), binding.keyboard, error) ||
            !writeIni(paths, (prefix + L"gamepad").c_str(), binding.gamepad, error) ||
            !writeIni(paths, (prefix + L"player").c_str(), binding.playerId, error) ||
            !writeIni(paths, (prefix + L"behavior").c_str(), display_action::storedBehavior(action.behavior), error) ||
            !writeIni(paths, (prefix + L"monitor").c_str(), action.monitorPath, error) ||
            !writeIni(paths, (prefix + L"monitor_name").c_str(), action.monitorName, error) ||
            !writeIni(paths, (prefix + L"first").c_str(), std::to_wstring(action.first), error) ||
            !writeIni(paths, (prefix + L"second").c_str(), std::to_wstring(action.second), error)) return false;
    }
    if (!writeIni(paths, L"binding_schema_v2", L"1", error)) return false;
    const bool saved =
           writeIni(paths, L"library_root", settings.libraryRoot, error) &&
           writeIni(paths, L"tables_root", settings.tablesRoot, error) &&
           writeIni(paths, L"update_feed", settings.updateFeed, error) &&
           writeIni(paths, L"show_installation_info", settings.showInstallationInfo ? L"1" : L"0", error) &&
           writeIni(paths, L"update_notifications", settings.updateNotifications ? L"1" : L"0", error) &&
           writeIni(paths, L"publisher_key_override",
                    settings.publisherKeyOverride, error) &&
           writeIni(paths, L"vpx_executable", settings.vpxExecutable, error) &&
           writeIni(paths, L"vpmu_vpx_executable", settings.vpmuExecutable, error) &&
           writeIni(paths, L"layout_editor_gadget_root",
                    settings.layoutEditorGadgetRoot, error) &&
           saveRomPresentation(paths, settings, error) &&
           writeIni(paths, L"runtime_options",
                    encodeMultilineSetting(settings.runtimeOptions), error) &&
           writeIni(paths, L"insider_connected_enabled",
                    settings.insiderConnectedEnabled ? L"1" : L"0", error) &&
           writeIni(paths, L"topper_enabled",
                    settings.topperEnabled ? L"1" : L"0", error) &&
           writeIni(paths, L"vpx_editor_launch",
                    settings.vpxEditorLaunch ? L"1" : L"0", error) &&
           writeIni(paths, L"protect_editor_rom_saves", settings.protectEditorRomSaves ? L"1" : L"0", error) &&
           writeIni(paths, L"remember_rom_placement",
                    settings.rememberRomPlacement ? L"1" : L"0", error) &&
           writeIni(paths, L"toolkit_always_on_top",
                    settings.toolkitAlwaysOnTop ? L"1" : L"0", error) &&
           writeIni(paths, L"auto_open_toolkit", settings.autoOpenToolkit ? L"1" : L"0", error) &&
           writeIni(paths, L"show_fps", settings.showFps ? L"1" : L"0",
                    error) &&
           writeIni(paths, L"switch_view", settings.switchView, error) &&
           writeIni(paths, L"gallery_card_size", std::to_wstring(settings.galleryCardSize), error) &&
           writeIni(paths, L"launchpad_palette",
                    settings.launchpadPalette, error) &&
           writeIni(paths, L"login_hotkey", settings.loginHotkey, error) &&
           writeIni(paths, L"viewer_player_uuid", wide(settings.viewerPlayerUuid), error) &&
           writeIni(paths, L"login_scanner_port",
                    settings.loginScannerPort, error) &&
           writeIni(paths, L"login_scanner_baud",
                    std::to_wstring(settings.loginScannerBaud), error) &&
           writeIni(paths, L"minimize_preference",
                    settings.minimizePreference, error) &&
           writeIni(paths, L"close_to_tray", settings.closeToTray ? L"1" : L"0", error) &&
           writeIni(paths, L"display_toggle_monitor", settings.displayToggleMonitor, error) &&
           writeIni(paths, L"table_filename_preference", settings.tableFilenamePreference, error) &&
           writeIni(paths, L"newer_table_preference", settings.newerTablePreference, error) &&
           writeIni(paths,L"machine_setup_status",settings.machineSetupStatus,error) &&
           writeIni(paths,L"machine_type",settings.machineType,error) &&
           writeIni(paths,L"automatic_table_defaults",settings.automaticTableDefaults ? L"1" : L"0",error);
    if (!saved) return false;
    if (!removeRetiredSetting(paths, L"last_page") ||
        !removeRetiredSetting(paths, L"advanced_mode")) {
        setError(error, L"Cannot remove retired Advanced-mode settings: " +
                            windowsError(GetLastError()));
        return false;
    }
    if (!writeIni(paths, L"table_directory_count",
                  std::to_wstring(settings.tableDirectories.size()), error))
        return false;
    for (size_t index = 0; index < settings.tableDirectories.size(); ++index)
        if (!writeIni(paths,
                      (L"table_directory_" + std::to_wstring(index)).c_str(),
                      settings.tableDirectories[index], error))
            return false;
    if (!writeIni(paths, L"game_selection_count",
                  std::to_wstring(settings.gameSelections.size()), error))
        return false;
    for (size_t index = 0; index < settings.gameSelections.size(); ++index) {
        const std::wstring prefix = L"game_selection_" +
                                    std::to_wstring(index) + L"_";
        const GameSelection &selection = settings.gameSelections[index];
        const auto preserveLegacy = [&](const wchar_t *suffix, const std::wstring &value) {
            const auto key = prefix + suffix;
            if (value.empty() && iniValue(paths, key.c_str()).empty()) return true;
            return writeIni(paths, key.c_str(), value, error);
        };
        const auto writePreferences = [&](const std::wstring &key, const RomPreferences &prefs) {
            return writeIni(paths, (key + L"show_startup_messages").c_str(),
                      prefs.showStartupMessages.has_value() ?
                          (*prefs.showStartupMessages ? L"1" : L"0") : L"", error) &&
            writeIni(paths, (key + L"factory_config_invalid").c_str(),
                      std::to_wstring(
                          prefs.runtimeOverrides.factoryConfigInvalid),
                      error) &&
            writeIni(paths, (key + L"qr_reader_disconnected").c_str(),
                      std::to_wstring(
                          prefs.runtimeOverrides.qrReaderDisconnected),
                      error) &&
            writeIni(paths, (key + L"insider_connected").c_str(),
                      std::to_wstring(
                          prefs.runtimeOverrides.insiderConnected),
                      error) &&
            writeIni(paths, (key + L"topper").c_str(),
                      std::to_wstring(prefs.runtimeOverrides.topper),
                      error) &&
            writeIni(paths, (key + L"topper_source").c_str(),
                      prefs.topperSource, error) &&
            writeIni(paths, (key + L"spike2_direct_video").c_str(),
                      std::to_wstring(prefs.runtimeOverrides.spike2DirectVideo),
                      error) &&
            writeIni(paths, (key + L"spike2_serialized").c_str(),
                      std::to_wstring(prefs.runtimeOverrides.spike2Serialized),
                      error);
        };
        if (!writePreferences(prefix, selection.stock) ||
            !preserveLegacy(L"edition_count", selection.editions.empty() ? L"" :
                            std::to_wstring(selection.editions.size()))) return false;
        size_t edition = 0;
        for (const auto &[name, prefs] : selection.editions) {
            const auto key = prefix + L"edition_" + std::to_wstring(edition++) + L"_";
            if (!writeIni(paths, (key + L"name").c_str(), name, error) ||
                !writePreferences(key, prefs)) return false;
        }
        if (!writeIni(paths, (prefix + L"identity").c_str(),
                      selection.identity, error) ||
            !preserveLegacy(L"library_directory", selection.libraryDirectory) ||
            !preserveLegacy(L"cpu_backend", selection.legacyCpuBackend) ||
            !writeIni(paths, (prefix + L"table_file").c_str(),
                      selection.tableFile, error) ||
            !writeIni(paths, (prefix + L"manual_table_selection").c_str(),
                      selection.manualTableSelection ? L"1" : L"0", error) ||
            !writeIni(paths, (prefix + L"ignored_newer_table").c_str(),
                      selection.ignoredNewerTable, error) ||
            !writeIni(paths, (prefix + L"integration_file").c_str(),
                      selection.integrationOverrideFile, error) ||
            !writeIni(paths, (prefix + L"integration").c_str(),
                      selection.integrationOverride, error) ||
            !writeIni(paths, (prefix + L"pinmame_rom_name").c_str(),
                      selection.pinMameRomName, error) ||
            !writeIni(paths, (prefix + L"rom_root").c_str(),
                      selection.romRoot, error) ||
            !writeIni(paths, (prefix + L"detected_file").c_str(),
                      selection.detectedFile, error) ||
            !writeIni(paths, (prefix + L"detected_integration").c_str(),
                      selection.detectedIntegration, error) ||
            !writeIni(paths, (prefix + L"detected_integration_revision").c_str(),
                      selection.detectedIntegrationRevision, error) ||
            !writeIni(paths, (prefix + L"detected_rom_requirement").c_str(),
                      selection.detectedRomRequirement, error) ||
            !writeIni(paths, (prefix + L"detected_rom_name").c_str(),
                      selection.detectedRomName, error) ||
            !writeIni(paths, (prefix + L"detected_rom_candidates").c_str(),
                      selection.detectedRomCandidates, error))
            return false;
    }
    if (!writeIni(paths, L"dashboard_preference_count",
                  std::to_wstring(settings.dashboardPreferences.size()), error))
        return false;
    for (size_t index = 0; index < settings.dashboardPreferences.size(); ++index) {
        const std::wstring prefix = L"dashboard_preference_" +
                                    std::to_wstring(index) + L"_";
        const kiki::launchpad::dashboard::ItemPreference &preference =
            settings.dashboardPreferences[index];
        if (!writeIni(paths, (prefix + L"directory").c_str(),
                      preference.directory, error) ||
            !writeIni(paths, (prefix + L"display_name").c_str(),
                      preference.displayName, error) ||
            !writeIni(paths, (prefix + L"artwork_path").c_str(),
                      preference.artworkPath, error) ||
            !writeIni(paths, (prefix + L"update_notifications").c_str(),
                      preference.updateNotifications ? L"1" : L"0", error) ||
            !writeIni(paths, (prefix + L"favorite").c_str(),
                      preference.favorite ? L"1" : L"0", error))
            return false;
    }
    return true;
}

}  // namespace kiki::native::workbench
