#define NOMINMAX
#include "VpmuInstall.h"
#include "VpxLaunchCommand.h"
#include "modules/game_import/vps/TablePackage.h"
#include <fstream>
#include <iostream>

using namespace kiki::native;
namespace fs = std::filesystem;

int wmain(int argc, wchar_t **argv) {
    if (argc < 4) return 2;
    const std::wstring mode = argv[1];
    const fs::path source = argv[2], target = argv[3];
    // Stand in for the user-selected builder. Require its actual CLI contract.
    if (mode == L"--build" && argc == 5 && target == L"--out")
        return CopyFileW(source.c_str(), (fs::path(argv[4]) / source.filename()).c_str(), TRUE) ? 0 : 1;
    const std::atomic<bool> cancel{mode == L"cancel"};
    std::wstring error;
    if (mode == L"script") {
        std::ifstream file(source, std::ios::binary);
        const std::string script{std::istreambuf_iterator<char>(file), {}};
        if (table_script::integrationFromScript(script) != table_script::Integration::Vpmu) return 1;
        const auto set = table_script::pinMameRomFromScript(script);
        std::cout << set.name << std::endl;
        return set.name.empty() ? 1 : 0;
    }
    if (mode == L"inspect") {
        error = vpmu_setup::checkSet(source);
        if (!error.empty()) std::wcerr << error << std::endl;
        return error.empty() ? 0 : 1;
    }
    if (mode == L"player") {
        const auto options = vpmu_setup::launchOptions(source);
        std::wcout << vpxsetup::vpxLaunchCommandLine(source.wstring(), target.wstring(), false, options);
        return 0;
    }
    if (mode == L"paths") {
        return vpmu_setup::romPathFolder(argv[2], L"test_123.zip") == target ? 0 : 1;
    }
    if (mode == L"folder" && argc == 7) {
        const auto folder = vpmu_setup::romFolder(source, argv[4], "test_123", argv[5], argv[6]);
        if (folder != target) {
            std::wcerr << L"Unexpected ROM folder: " << folder.wstring() << std::endl;
            return 1;
        }
        const auto advice = vpmu_setup::romAdvice(folder, "test_123");
        if (advice.find(target.wstring()) == std::wstring::npos) {
            std::wcerr << L"Expected " << target.wstring() << L" in: " << advice << std::endl;
            return 1;
        }
        return 0;
    }
    if (mode == L"rom" || mode == L"cancel") {
        error = vpmu_setup::installSet(target, "test_123", source, argc == 5 ? argv[4] : L"", cancel);
    } else if (mode == L"table") {
        table_package::Members members;
        if (!zip::inspectArchive(source.wstring(), &members, &error)) return 1;
        for (const auto &entry : members) {
            if (!table_package::tableEntry(entry)) continue;
            if (argc == 5 && wide(entry.name) != argv[4]) continue;
            const auto files = table_package::plan(members, entry.name);
            if (files.empty()) return 1;
            error = table_package::install(source, files, target, cancel);
            if (!error.empty()) std::wcerr << error << std::endl;
            return error.empty() ? 0 : 1;
        }
        return 1;
    } else return 2;
    if (!error.empty()) std::wcerr << error << std::endl;
    return error.empty() ? 0 : 1;
}
