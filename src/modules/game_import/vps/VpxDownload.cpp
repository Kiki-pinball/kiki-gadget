#define NOMINMAX
#include "VpxDownload.h"
#include "modules/game_import/archive/zip/Zip.h"
#include "modules/game_import/archive/rar/Rar.h"
#include "modules/game_import/archive/sevenzip/SevenZip.h"
#include "platform/windows/PortableEnvironment.h"
#include <objbase.h>
#include <algorithm>
#include <fstream>
#include <sstream>

namespace kiki::native::vps_import {
namespace {
std::string signature(const std::wstring &path) {
    std::ifstream stream(std::filesystem::path(path), std::ios::binary);
    std::string bytes(8, '\0'); stream.read(bytes.data(), 8); bytes.resize(stream.gcount()); return bytes;
}
enum class Format { Vpx, Zip, Rar, SevenZip, Unknown };
Format format(const std::wstring &path) {
    const auto bytes = signature(path);
    if (bytes == std::string("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8)) return Format::Vpx;
    if (bytes.compare(0,4,"PK\x03\x04",4) == 0) return Format::Zip;
    if (bytes.compare(0,6,"Rar!\x1A\x07",6) == 0) return Format::Rar;
    if (bytes.compare(0,6,"7z\xBC\xAF\x27\x1C",6) == 0) return Format::SevenZip;
    return Format::Unknown;
}
}
std::vector<size_t> searchGames(const backglass::Database &db, const std::wstring &query) {
    std::wistringstream words(backglass::foldedForMatch(query));
    std::vector<std::wstring> tokens; std::wstring word;
    while (words >> word) tokens.push_back(word);
    std::vector<size_t> matches;
    for (size_t i = 0; i < db.games.size(); ++i) {
        const auto &game = db.games[i]; if (game.tables.empty()) continue;
        std::wstring fields = game.name + L" " + game.manufacturer + L" " + std::to_wstring(game.year);
        for (const auto &table : game.tables) {
            fields += L" " + table.comment;
            for (const auto &author : table.authors) fields += L" " + author;
        }
        fields = backglass::foldedForMatch(fields);
        if (std::all_of(tokens.begin(), tokens.end(), [&](const auto &token) { return fields.find(token) != fields.npos; }))
            matches.push_back(i);
    }
    std::stable_sort(matches.begin(), matches.end(), [&](size_t a, size_t b) {
        return backglass::foldedForMatch(db.games[a].name) < backglass::foldedForMatch(db.games[b].name);
    });
    return matches;
}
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
std::wstring suggestedFolder(const backglass::VpsGame &game) {
    std::wstring name = game.name, detail = game.manufacturer;
    if (game.year > 0) detail += (detail.empty() ? L"" : L" ") + std::to_wstring(game.year);
    if (!detail.empty()) name += L" (" + detail + L")";
    for (auto &c : name) if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) c = L'-';
    name.resize(std::min<size_t>(name.size(), 150));
    while (!name.empty() && (name.back() == L' ' || name.back() == L'.')) name.pop_back();
    return folderProblem(name).empty() ? name : L"New table";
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
bool inspectDownload(const std::wstring &path, const std::wstring &serverName,
                     std::vector<std::string> *members, std::wstring *error) {
    members->clear(); const auto kind = format(path);
    std::error_code sizeError;
    const auto fileSize = std::filesystem::file_size(path, sizeError);
    if (sizeError) { *error = L"Could not read the downloaded file."; return false; }
    if (kind == Format::Vpx && fileSize > 1024ULL * 1024 * 1024) {
        *error = L"The VPX table exceeds the 1 GB installation limit."; return false;
    }
    if (kind == Format::Vpx && isVpx(path)) {
        auto name = memberFileName(utf8(serverName));
        if (name.empty() || _wcsicmp(std::filesystem::path(name).extension().c_str(), L".vpx") || !folderProblem(name).empty()) name = L"Table.vpx";
        members->push_back(utf8(name)); return true;
    }
    std::vector<zip::ArchiveMember> archive;
    bool ok = false;
    if (kind == Format::Zip) ok = zip::inspectArchive(path, &archive, error);
    else if (kind == Format::Rar) ok = rar::inspectArchive(path, &archive, error);
    else if (kind == Format::SevenZip) ok = sevenzip::inspectArchive(path, &archive, error);
    else { *error = L"The download is not a VPX table or a supported ZIP, RAR, or 7z archive."; return false; }
    if (!ok) return false;
    for (const auto &entry : archive) {
        const auto name = memberFileName(entry.name);
        if (!entry.directory && entry.name.find("__MACOSX") == entry.name.npos &&
            !name.empty() && name.rfind(L"._",0) != 0 && folderProblem(name).empty() &&
            !_wcsicmp(std::filesystem::path(name).extension().c_str(), L".vpx") &&
            entry.uncompressedBytes <= 1024ULL * 1024 * 1024) members->push_back(entry.name);
    }
    if (members->empty()) { *error = L"This download contains no supported VPX table (maximum 1 GB per table)."; return false; }
    return true;
}
bool stageTable(const std::wstring &source, const std::string &member,
                const std::wstring &staged, std::wstring *error) {
    const auto kind = format(source); bool ok = false;
    if (kind == Format::Vpx) { ok = CopyFileW(source.c_str(), staged.c_str(), TRUE); if (!ok) *error = windowsError(GetLastError()); }
    else if (kind == Format::Zip) ok = zip::extractNamedMember(source, member, staged, error);
    else if (kind == Format::Rar) ok = rar::extractNamedMember(source, member, staged, error);
    else if (kind == Format::SevenZip) ok = sevenzip::extractNamedMember(source, member, staged, error);
    if (ok && !isVpx(staged)) { *error = L"The selected file does not contain a readable VPX table."; ok = false; }
    if (!ok) DeleteFileW(staged.c_str());
    return ok;
}
} // namespace kiki::native::vps_import
