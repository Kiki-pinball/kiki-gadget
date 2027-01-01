// Legacy settings in the public edition: no edition aliases or extra
// stripped keys, and the one-time table-file migration keys.
#include "LegacySettings.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace legacy = kiki::native::workbench::legacy;

namespace {

int failures = 0;

void expect(bool condition, const char *what) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

}  // namespace

int main() {
#ifndef KIKI_RUNTIME_OPTION_CATALOG
    expect(legacy::optionNames(legacy::kTopperOption).size() == 1, "public topper has one name");
    expect(legacy::legacyOptionName(legacy::kTopperOption) == nullptr, "public topper has no alias");
    expect(legacy::withoutOptions(L"KIKI_SPIKE2_VIDEO=gstreamer", legacy::launchStrippedOptions()).empty(),
           "retired video backend is not forwarded");
#endif
    const std::wstring options = L"KIKI_WINDOWS_TIMER_POLICY=1\r\nKIKI_SPIKE2_SERIAL=1";
    expect(legacy::withoutOptions(options, legacy::launchStrippedOptions()) ==
               L"\r\nKIKI_SPIKE2_SERIAL=1",
           "launch copy drops the timer policy");
    expect(legacy::withoutOptions(L"kiki_windows_timer_policy=1 X=1",
                                  legacy::launchStrippedOptions(), true) == L" X=1",
           "launch copy ignores case like Windows environment names");
    const auto topper = legacy::optionNames(legacy::kTopperOption);
    expect(legacy::managedOptionState(L"KIKI_RUNTIME_OPTIONAL_FEATURE_TOPPER=on", topper) == 1,
           "saved topper on");
    expect(legacy::managedOptionState(L"KIKI_RUNTIME_OPTIONAL_FEATURE_TOPPER=0", topper) == 0,
           "saved topper off");
    expect(legacy::managedOptionState(L"KIKI_RUNTIME_OPTIONAL_FEATURE_TOPPER", topper) == 1,
           "bare topper name");
    expect(legacy::managedOptionState(L"OTHER=1", topper) == -1, "no topper saved");

    expect(legacy::legacyTableFileKey(L"deadpool_table_file"), "plain legacy key");
    expect(legacy::legacyTableFileKey(L"Venom_Table_FILE"), "mixed-case legacy key");
    expect(!legacy::legacyTableFileKey(L"game_selection_0_table_file"), "numbered selection key");
    expect(!legacy::legacyTableFileKey(L"game_selection_12_table_file"), "numbered selection key");
    expect(!legacy::legacyTableFileKey(L"_table_file"), "suffix alone");
    expect(!legacy::legacyTableFileKey(L"tables_root"), "unrelated key");

    // A key list longer than the first buffer is read again, not cut short.
    const auto ini = std::filesystem::temp_directory_path() /
        (L"kiki-legacy-settings-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(GetTickCount64()) + L".ini");
    {
        std::ofstream out(ini, std::ios::binary | std::ios::trunc);
        out << "[workbench]\r\nVenom_Table_File=C:\\Tables\\Venom\\venom.vpx\r\n";
        out << "game_selection_0_table_file=C:\\Tables\\Jaws\\jaws.vpx\r\n";
        for (int i = 0; i < 200; ++i) out << "filler_setting_" << i << "=1\r\n";
        out << "deadpool_table_file=C:\\Tables\\Deadpool\\deadpool.vpx\r\n";
    }
    const auto keys = legacy::legacyTableFileKeys(ini.wstring(), 64);
    expect(keys.size() == 2, "both legacy keys found after truncation");
    expect(keys.size() == 2 && keys[0] == L"Venom_Table_File" && keys[1] == L"deadpool_table_file",
           "legacy keys in file order");
    std::error_code ec;
    std::filesystem::remove(ini, ec);
    return failures == 0 ? 0 : 1;
}
