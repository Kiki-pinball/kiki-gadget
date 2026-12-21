#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "TableCompanions.h"
#include "modules/updates/installation/IniFileDetail.h"

#include <windows.h>

#include <filesystem>
#include <algorithm>
#include <string_view>
#include <fstream>
#include <array>
#include <map>
#include <atomic>

namespace kiki::native::table_companions {
namespace {

namespace fs = std::filesystem;
std::wstring uniqueSuffix(const wchar_t *kind) {
    static std::atomic<unsigned> sequence{0};
    return std::wstring(kind) + std::to_wstring(GetTickCount64()) + L"-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(sequence++);
}

enum class FileState { Missing, Present, Failed };

std::uint64_t fileStamp(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return 0;
    std::uint64_t hash = 14695981039346656037ull;
    std::array<char, 16384> bytes;
    while (input) {
        input.read(bytes.data(), bytes.size());
        for (std::streamsize i = 0; i < input.gcount(); ++i) {
            hash ^= static_cast<unsigned char>(bytes[i]);
            hash *= 1099511628211ull;
        }
    }
    return input.eof() ? hash : 0;
}

FileState inspect(const fs::path &path, std::vector<std::wstring> &errors) {
    std::error_code error;
    const auto status = fs::status(path, error);
    if (status.type() == fs::file_type::not_found) return FileState::Missing;
    if (!error && fs::is_regular_file(status)) return FileState::Present;
    errors.push_back(L"Cannot use table companion: " + path.wstring() +
                            L" (not a readable regular file).");
    return FileState::Failed;
}

void createDefault(const fs::path &destination, std::string_view bytes,
                   PreparationResult &result) {
    // CREATE_NEW also protects a file that appeared after the inspection.
    HANDLE file = CreateFileW(destination.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        result.errors.push_back(L"Cannot create table companion: " +
                                destination.wstring() + L" (Windows error " +
                                std::to_wstring(GetLastError()) + L").");
        return;
    }
    DWORD written = 0;
    const bool ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                             &written, nullptr) && written == bytes.size() &&
                    FlushFileBuffers(file);
    const DWORD error = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(destination.c_str());
        result.errors.push_back(L"Cannot write table companion: " +
                                destination.wstring() + L" (Windows error " +
                                std::to_wstring(error) + L").");
        return;
    }
    result.created.push_back(destination.wstring());
}

// Sharing must retain settings that exist only in the individual INI. Explicit
// shared values still win; no game/platform-specific setting list is needed.
bool carryMissingIni(const std::wstring &source, const std::wstring &destination,
                     std::uint64_t sourceStamp, std::uint64_t sharedStamp,
                     PreparationResult &result) {
    namespace ini = maintenance::detail;
    std::string individual, shared; std::wstring error;
    if (!ini::readSmallFile(source, &individual, &error) ||
        !ini::readSmallFile(destination, &shared, &error)) {
        result.errors.push_back(error); return false;
    }
    const auto before = shared;
    std::string section;
    for (size_t start = 0; start < individual.size();) {
        const auto end = individual.find('\n', start);
        auto line = ini::trim(std::string_view(individual).substr(start,
            (end == std::string::npos ? individual.size() : end) - start));
        if (start == 0 && line.substr(0,3) == "\xEF\xBB\xBF") line.remove_prefix(3);
        if (line.size() >= 2 && line.front() == '[' && line.back() == ']')
            section = std::string(ini::trim(line.substr(1,line.size()-2)));
        else if (!section.empty() && !line.empty() && line.front() != ';' && line.front() != '#') {
            const auto equal = line.find('=');
            if (equal != std::string_view::npos) {
                const auto key = std::string(ini::trim(line.substr(0,equal)));
                const auto found = ini::locate(shared, section, key);
                if (!key.empty() && found.keyStart == std::string::npos) {
                    const auto newline = ini::newlineOf(shared);
                    std::string setting = key + " = " + ini::locate(individual,section,key).rawValue + newline;
                    if (found.sectionFound && found.sectionEnd && shared[found.sectionEnd-1] != '\n') setting = newline + setting;
                    ini::spliceSetting(&shared,found,section,setting,newline);
                }
            }
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    if (before == shared) return true;
    const auto suffix = uniqueSuffix(L".kiki-shared-");
    const auto backup = destination + suffix + L".bak", temporary = destination + suffix + L".tmp";
    if (!CopyFileW(destination.c_str(),backup.c_str(),TRUE)) {
        result.errors.push_back(L"Cannot preserve shared settings: " + destination); return false;
    }
    result.backups.push_back(backup);
    createDefault(temporary,shared,result);
    if (std::find(result.created.begin(),result.created.end(),temporary) == result.created.end()) return false;
    result.created.erase(std::remove(result.created.begin(),result.created.end(),temporary),result.created.end());
    if (fileStamp(source) != sourceStamp || fileStamp(destination) != sharedStamp ||
        !MoveFileExW(temporary.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.c_str());
        result.errors.push_back(L"Shared settings changed; kept the individual INI: " + source); return false;
    }
    result.copied.push_back(destination);
    return true;
}

}  // namespace

OverridePolicy parseOverridePolicy(std::wstring_view stored) {
    if (stored == L"shared") return OverridePolicy::UseShared;
    if (stored == L"individual") return OverridePolicy::KeepIndividual;
    return OverridePolicy::Ask;
}

bool needsReview(const Plan &plan, bool modeWasAsked, OverridePolicy policy) {
    return modeWasAsked || !plan.errors.empty() ||
        (!plan.overrides.empty() && (!plan.shared || policy == OverridePolicy::Ask)) ||
        std::any_of(plan.actions.begin(), plan.actions.end(), [](const auto &action) {
            return action.kind == ActionKind::ConvertScv || action.kind == ActionKind::NixieIni;
        });
}

Plan plan(const std::wstring &previousTable, const std::wstring &newTable,
          companion_files::Mode mode, companion_files::LayoutFormat format,
          const std::wstring &globalIni) {
    namespace files = companion_files;
    Plan result;
    result.layoutFormat = format;
    if (mode == files::Mode::Leave) return result;
    const fs::path table(newTable);
    result.directory = table.parent_path().wstring();
    result.shared = mode == files::Mode::Shared;
    if (newTable.empty() || _wcsicmp(table.extension().c_str(), L".vpx") != 0 ||
        inspect(table, result.errors) != FileState::Present) {
        if (result.errors.empty())
            result.errors.push_back(L"Choose an existing .vpx table first.");
        return result;
    }
    for (const auto kind : files::kinds) {
        const auto destination = files::namedPath(table, kind, mode);
        const auto specific = files::namedPath(table, kind);
        const auto destinationState = inspect(destination, result.errors);
        if (destinationState == FileState::Failed) continue;
        if (mode == files::Mode::Shared && files::regularFile(specific) &&
            !files::samePath(specific, destination)) {
            result.overrides.push_back({specific.wstring(), destination.wstring(),
                fileStamp(specific), destinationState == FileState::Present ? fileStamp(destination) : 0});
        }
        if (destinationState == FileState::Present) {
            result.carriedFiles.push_back(destination.wstring());
            result.notes.push_back(L"Keep existing: " + destination.wstring());
            continue;
        }
        // Do not create a table-specific shadow of an effective folder file.
        if (mode != files::Mode::Shared) {
            const auto effective = files::existing(table, kind);
            if (!effective.empty()) {
                result.carriedFiles.push_back(effective.wstring());
                continue;
            }
        }
        auto source = mode == files::Mode::Shared ? files::existing(table, kind) : fs::path();
        if (source.empty() && !previousTable.empty()) source = files::existing(previousTable, kind);
        if (!source.empty()) {
            const auto stamp = fileStamp(source);
            if (!stamp) { result.errors.push_back(L"Cannot read " + source.wstring()); continue; }
            // A shared backglass can serve other tables; only table-specific
            // backglasses participate in the legacy rename route.
            const bool move = mode != files::Mode::Shared && kind == files::Kind::Backglass &&
                files::samePath(source, files::namedPath(previousTable, kind));
            result.carriedFiles.push_back(destination.wstring());
            result.actions.push_back({move ? ActionKind::MoveBackglass : ActionKind::Copy,
                source.wstring(), destination.wstring(), stamp});
        } else {
            if (format == files::LayoutFormat::Nixie && kind == files::Kind::Nixie) {
                auto legacy = files::existing(table, files::Kind::ScoreView);
                if (legacy.empty() && !previousTable.empty()) legacy = files::existing(previousTable, files::Kind::ScoreView);
                if (!legacy.empty()) {
                    // Keep relative glass/image paths valid: the normal version-copy route
                    // is within one folder. Cross-folder layout migration needs its assets too.
                    if (!files::samePath(legacy.parent_path(), destination.parent_path())) {
                        result.errors.push_back(L"Move the layout and its relative assets into the table folder before converting: " + legacy.wstring());
                        continue;
                    }
                    const auto stamp = fileStamp(legacy);
                    if (!stamp) { result.errors.push_back(L"Cannot read " + legacy.wstring()); continue; }
                    result.carriedFiles.push_back(destination.wstring());
                    result.actions.push_back({ActionKind::ConvertScv, legacy.wstring(), destination.wstring(), stamp});
                    continue;
                }
            }
        }
    }
    if (format == files::LayoutFormat::Nixie) {
        std::vector<Action> settings;
        const auto addSettings = [&](const fs::path &source, const fs::path &destination) {
            if (!source.empty() && files::needsNixieSettings(source) &&
                std::none_of(settings.begin(), settings.end(), [&](const auto &action) { return files::samePath(action.destination,destination); }))
                settings.push_back({ActionKind::NixieIni, destination.wstring(), destination.wstring(), fileStamp(source)});
        };
        addSettings(files::namedPath(table, files::Kind::Ini), files::namedPath(table, files::Kind::Ini));
        addSettings(files::namedPath(table, files::Kind::Ini, files::Mode::Shared), files::namedPath(table, files::Kind::Ini, files::Mode::Shared));
        for (const auto &action : result.actions)
            if (action.kind == ActionKind::Copy && fs::path(action.destination).extension() == L".ini")
                addSettings(action.source, action.destination);
        addSettings(globalIni, globalIni);
        result.actions.insert(result.actions.end(), settings.begin(), settings.end());
    }
    return result;
}

std::wstring sharedIniOverrideKey(const std::wstring &table) {
    namespace files = companion_files;
    const auto specific = files::namedPath(table, files::Kind::Ini);
    const auto shared = files::namedPath(table, files::Kind::Ini, files::Mode::Shared);
    if (files::samePath(specific, shared) || !files::regularFile(specific) || !files::regularFile(shared)) return {};
    auto key = specific.lexically_normal().wstring();
    for (auto &ch : key) ch = static_cast<wchar_t>(std::towlower(ch));
    return key + L"|" + std::to_wstring(fileStamp(specific)) + L"|" + std::to_wstring(fileStamp(shared));
}

std::wstring review(const Plan &plan) {
    const fs::path directory(plan.directory);
    const auto name = [&](const std::wstring &path) {
        const fs::path file(path);
        return companion_files::samePath(file.parent_path(), directory)
            ? file.filename().wstring() : file.wstring();
    };
    std::wstring text = L"Folder    " + plan.directory;
    const auto group = [&](ActionKind kind, const wchar_t *heading) {
        bool first = true;
        for (const auto &action : plan.actions) {
            if (action.kind != kind) continue;
            if (first) {
                text += L"\r\n\r\n";
                text += heading;
                first = false;
            }
            text += L"\r\n    " + name(action.source);
            if (!companion_files::samePath(action.source, action.destination))
                text += L"\r\n    \u2192  " + name(action.destination);
        }
    };
    group(ActionKind::Copy, plan.shared ? L"Create shared copies" : L"Copy for this version");
    group(ActionKind::MoveBackglass, L"Move backglass");
    group(ActionKind::ConvertScv, L"Convert to Nixie and keep the original");
    group(ActionKind::NixieIni, L"Back up the INI and switch from ScoreView to Nixie");
    bool existingHeading = false;
    for (const auto &file : plan.carriedFiles) {
        if (std::any_of(plan.actions.begin(), plan.actions.end(), [&](const auto &action) {
            return companion_files::samePath(file, action.destination);
        })) continue;
        if (!existingHeading) { text += L"\r\n\r\nKeep existing files"; existingHeading = true; }
        text += L"\r\n    " + name(file);
    }
    if (!plan.overrides.empty()) {
        text += L"\r\n\r\nBack up only if you use shared files";
        bool ini = false;
        for (const auto &file : plan.overrides) {
            text += L"\r\n    " + name(file.source);
            ini |= _wcsicmp(fs::path(file.source).extension().c_str(), L".ini") == 0;
        }
        text += L"\r\n\r\nBackups stay here with a .kiki-backup-… suffix.";
        if (ini) text += L" Only missing settings are added to the shared INI.";
    } else if (plan.shared) {
        text += L"\r\n\r\nVersions without their own files will use the shared files.";
    }
    for (const auto &error : plan.errors) text += L"\r\n\r\nCannot proceed\r\n" + error;
    return text;
}

PreparationResult apply(const Plan &plan, bool copyApproved, bool useSharedForSelectedTable) {
    PreparationResult result;
    std::map<std::wstring, std::uint64_t> writtenSettings;
    result.errors = plan.errors;
    if (!result.errors.empty() && plan.layoutFormat == companion_files::LayoutFormat::Nixie) return result;
    for (const auto &action : plan.actions) {
        if (action.kind == ActionKind::NixieIni) {
            if (!copyApproved || !result.errors.empty()) continue;
            if (!action.sourceStamp || fileStamp(action.source) != action.sourceStamp) {
                result.errors.push_back(L"The settings changed during review: " + action.source); continue;
            }
            std::ifstream input(fs::path(action.source), std::ios::binary);
            const std::string original((std::istreambuf_iterator<char>(input)), {});
            input.close();
            const auto changed = companion_files::addNixieSettings(original);
            const auto suffix = uniqueSuffix(L".kiki-nixie-");
            const auto backup = action.source + suffix + L".bak";
            const auto temporary = action.source + suffix + L".tmp";
            if (!CopyFileW(action.source.c_str(), backup.c_str(), TRUE)) {
                result.errors.push_back(L"Cannot preserve the settings before migration: " + action.source); continue;
            }
            result.backups.push_back(backup);
            createDefault(temporary, changed, result);
            if (std::find(result.created.begin(), result.created.end(), temporary) == result.created.end()) continue;
            result.created.erase(std::remove(result.created.begin(), result.created.end(), temporary), result.created.end());
            if (fileStamp(action.source) != action.sourceStamp ||
                !MoveFileExW(temporary.c_str(), action.destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                DeleteFileW(temporary.c_str());
                result.errors.push_back(L"Could not update the settings; the original was preserved: " + action.source);
            } else {
                result.copied.push_back(action.destination);
                writtenSettings[action.destination] = fileStamp(action.destination);
            }
        } else if (action.kind == ActionKind::ConvertScv) {
            if (!copyApproved) continue;
            if (!action.sourceStamp || fileStamp(action.source) != action.sourceStamp) {
                result.errors.push_back(L"The layout changed during review: " + action.source);
                continue;
            }
            std::ifstream input(fs::path(action.source), std::ios::binary);
            const std::string original((std::istreambuf_iterator<char>(input)), {});
            std::string converted; std::wstring error;
            if (input.bad() || fileStamp(action.source) != action.sourceStamp ||
                !companion_files::convertScvToNix(original, &converted, &error)) {
                result.errors.push_back(action.source + L": " + error);
                continue;
            }
            createDefault(action.destination, converted, result);
        } else if (action.kind == ActionKind::Copy || action.kind == ActionKind::MoveBackglass) {
            if (!copyApproved) continue;
            if (!action.sourceStamp || fileStamp(action.source) != action.sourceStamp) {
                result.errors.push_back(L"The source changed while the files were being reviewed: " + action.source);
                continue;
            }
            const bool saved = action.kind == ActionKind::MoveBackglass
                ? MoveFileExW(action.source.c_str(), action.destination.c_str(), MOVEFILE_WRITE_THROUGH) != 0
                : CopyFileW(action.source.c_str(), action.destination.c_str(), TRUE) != 0;
            if (saved) {
                result.copied.push_back(action.destination);
                if (fileStamp(action.destination) != action.sourceStamp)
                    result.errors.push_back(L"The prepared file changed during transfer; kept individual overrides: " + action.destination);
            }
            else
                result.errors.push_back(L"Cannot copy " + action.source +
                    L" to " + action.destination + L" (Windows error " +
                    std::to_wstring(GetLastError()) + L").");
        }
    }
    if (useSharedForSelectedTable && copyApproved && result.errors.empty()) {
        for (const auto &override : plan.overrides) {
            const auto sharedStamp = fileStamp(override.shared);
            const auto sourceExpected = writtenSettings.count(override.source) ? writtenSettings.at(override.source) : override.sourceStamp;
            const auto sharedExpected = writtenSettings.count(override.shared) ? writtenSettings.at(override.shared)
                : override.sharedStamp ? override.sharedStamp : override.sourceStamp;
            if (!sharedStamp || !override.sourceStamp || fileStamp(override.source) != sourceExpected || sharedStamp != sharedExpected) {
                result.errors.push_back(L"Files changed during review; kept the table override: " + override.source);
                continue;
            }
            const auto backup = override.source + uniqueSuffix(L".kiki-backup-");
            if (_wcsicmp(fs::path(override.source).extension().c_str(), L".ini") == 0 &&
                !carryMissingIni(override.source,override.shared,sourceExpected,sharedExpected,result)) continue;
            if (MoveFileExW(override.source.c_str(), backup.c_str(), MOVEFILE_WRITE_THROUGH))
                result.backups.push_back(backup);
            else result.errors.push_back(L"Could not back up the table override: " + override.source);
        }
    }
    return result;
}

}  // namespace kiki::native::table_companions
