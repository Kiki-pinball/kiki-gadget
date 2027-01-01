#define NOMINMAX
#include "VpxDownload.h"
#include "platform/windows/PortableEnvironment.h"
#include <objbase.h>
#include <algorithm>

namespace kiki::native::vps_import {
std::wstring folderProblem(const std::wstring &name) {
    if (name.empty() || name.size() > 160) return L"Enter a folder name of 1 to 160 characters.";
    if (name.back() == L' ' || name.back() == L'.' || name == L"." || name == L"..")
        return L"A folder name cannot end with a space or period.";
    for (auto c : name) if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) return L"Use a folder name without path separators or reserved characters.";
    auto stem = name.substr(0, name.find(L'.'));
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    std::transform(stem.begin(), stem.end(), stem.begin(), towupper);
    if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL" ||
        (stem.size() == 4 && (stem.substr(0,3) == L"COM" || stem.substr(0,3) == L"LPT") &&
         (wcschr(L"123456789\u00b9\u00b2\u00b3", stem[3])))) return L"That name is reserved by Windows.";
    return {};
}
std::wstring memberFileName(const std::string &member) {
    const auto at = member.find_last_of("/\\");
    return wide(member.substr(at == member.npos ? 0 : at + 1));
}
bool isVpx(const std::wstring &path) {
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IStorage *storage = nullptr, *game = nullptr; IStream *data = nullptr;
    const bool ok = SUCCEEDED(StgOpenStorage(path.c_str(), nullptr, STGM_READ | STGM_SHARE_DENY_WRITE,
        nullptr, 0, &storage)) && SUCCEEDED(storage->OpenStorage(L"GameStg", nullptr,
        STGM_READ | STGM_SHARE_EXCLUSIVE, nullptr, 0, &game)) &&
        SUCCEEDED(game->OpenStream(L"GameData", nullptr, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, &data));
    if (data) data->Release();
    if (game) game->Release();
    if (storage) storage->Release();
    if (SUCCEEDED(com)) CoUninitialize();
    return ok;
}
} // namespace kiki::native::vps_import
