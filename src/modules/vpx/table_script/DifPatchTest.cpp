#include "DifPatch.h"
#include "modules/vpx/setup/VpmuSetup.h"
#include <iostream>

int wmain(int argc, wchar_t **argv) {
    using namespace kiki::native;
    if (argc != 6) return 2;
    if (std::wstring(argv[5]) == L"enable") {
        std::wstring message;
        return vpmu_setup::enableForTable(argv[2], argv[3], &message) ? 0 : 1;
    }
    const std::atomic<bool> cancel{std::wstring(argv[5]) == L"cancel"};
    const auto error = dif_patch::apply(argv[1], argv[2], argv[3], argv[4], cancel);
    if (!error.empty()) {
        std::wcerr << error << L"\n";
        return 1;
    }
    return 0;
}
