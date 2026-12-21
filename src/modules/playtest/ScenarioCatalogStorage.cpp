#include "ScenarioCatalogDetail.h"

#include "../../platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::playtest {

using namespace detail;

bool saveValidatedScenarioAtomically(const std::wstring &path,
                                     std::string_view bytes,
                                     std::wstring *error) {
    Scenario validated;
    if (!parse(bytes, path, &validated, error)) return false;
    const fs::path target(path);
    std::error_code failure;
    fs::create_directories(target.parent_path(), failure);
    if (failure) {
        if (error) *error = L"Cannot create the playtest directory: " +
                            wide(failure.message());
        return false;
    }
    const std::wstring temporary = path + L".tmp";
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error) *error = L"Cannot create the temporary playtest file.";
        return false;
    }
    DWORD written = 0;
    const bool complete = WriteFile(
        file, bytes.data(), static_cast<DWORD>(bytes.size()), &written,
        nullptr) && written == bytes.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if (!complete || !MoveFileExW(
            temporary.c_str(), path.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD code = GetLastError();
        DeleteFileW(temporary.c_str());
        if (error) *error = L"Cannot save the playtest atomically: " +
                            windowsError(code);
        return false;
    }
    if (error) error->clear();
    return true;
}

std::wstring directory(const std::wstring &tableDirectory) {
    return joinPath(joinPath(tableDirectory, L"kiki"), L"playtests");
}

bool isCompatible(const Scenario &scenario, const std::wstring &profileId) {
    return matchesProfile(scenario, profileId);
}

std::vector<Scenario> load(const std::wstring &tableDirectory,
                           const std::wstring &profileId,
                           std::wstring *warning, CatalogScope scope) {
    std::vector<Scenario> result;
    std::wstring manifestError;
    if (!loadEmbeddedManifest(&result, &manifestError))
        result.push_back(builtInScenario());
    else if (scope == CatalogScope::ThisGame)
        result.erase(std::remove_if(result.begin(), result.end(),
            [&](const Scenario &scenario) {
                return !matchesProfile(scenario, profileId);
            }), result.end());
    std::wstring warnings = manifestError;
    if (!warnings.empty()) warnings += L"\r\n";
    if (tableDirectory.empty()) {
        if (warning) *warning = warnings;
        return result;
    }
    std::error_code failure;
    const fs::path folder(directory(tableDirectory));
    if (fs::is_directory(folder, failure)) {
        std::vector<fs::path> files;
        for (const auto &entry : fs::directory_iterator(folder, failure)) {
            if (failure) break;
            if (entry.is_regular_file() &&
                _wcsicmp(entry.path().extension().c_str(), L".json") == 0)
                files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        for (const fs::path &file : files) {
            std::string bytes;
            Scenario scenario;
            std::wstring error;
            if (!readFile(file.wstring(), &bytes) ||
                !parse(bytes, file.wstring(), &scenario, &error)) {
                warnings += file.filename().wstring() + L": " + error + L"\r\n";
                continue;
            }
            if (scope == CatalogScope::AllGames || matchesProfile(scenario, profileId))
                result.push_back(std::move(scenario));
        }
    }
    if (warning) *warning = warnings;
    return result;
}

bool createTemplate(const std::wstring &tableDirectory,
                    const std::wstring &profileId,
                    std::wstring *path, std::wstring *error) {
    if (tableDirectory.empty()) {
        if (error) *error = L"Choose a game before creating a playtest.";
        return false;
    }
    const fs::path folder(directory(tableDirectory));
    std::error_code failure;
    fs::create_directories(folder, failure);
    if (failure) {
        if (error) *error = L"Cannot create the playtests folder: " +
                            wide(failure.message());
        return false;
    }
    fs::path target = folder / L"my-playtest.json";
    for (int suffix = 2; fs::exists(target, failure) && suffix < 1000; ++suffix)
        target = folder / (L"my-playtest-" + std::to_wstring(suffix) + L".json");
    const std::string profile = utf8(profileId);
    const std::string contents =
        "{\r\n"
        "  \"schema\": \"kiki-playtest/v1\",\r\n"
        "  \"id\": \"my-playtest\",\r\n"
        "  \"name\": \"My playtest\",\r\n"
        "  \"description\": \"Example cabinet inputs using the active game switch names. This example does not verify game start.\",\r\n"
        "  \"profiles\": [\"" + profile + "\"],\r\n"
        "  \"actions\": [\r\n"
        "    {\r\n"
        "      \"name\": \"Full route\",\r\n"
        "      \"description\": \"Wait for attract mode and choose Run. Requires Left Coin and Start Button in Switch Reference. Completion means the inputs were sent.\",\r\n"
        "      \"steps\": [\r\n"
        "        { \"pulse\": \"Left Coin\", \"hold_ms\": 120, \"gap_ms\": 350 },\r\n"
        "        { \"pulse\": \"Start Button\", \"hold_ms\": 120 }\r\n"
        "      ]\r\n"
        "    }\r\n"
        "  ]\r\n"
        "}\r\n";
    HANDLE file = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error) *error = L"Cannot create playtest template: " +
                            windowsError(GetLastError());
        return false;
    }
    DWORD written = 0;
    const bool ok = WriteFile(file, contents.data(),
                              static_cast<DWORD>(contents.size()), &written,
                              nullptr) && written == contents.size() &&
                    FlushFileBuffers(file);
    const DWORD failureCode = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(target.c_str());
        if (error) *error = L"Cannot save playtest template: " +
                            windowsError(failureCode);
        return false;
    }
    if (path) *path = target.wstring();
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::playtest
