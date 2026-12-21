#include "MediaCatalog.h"
#include "core/SignedUpdateContract.h"
#include "modules/updates/installation/IniFileDetail.h"
#include "modules/vpx/companion_files/CompanionFiles.h"

namespace kiki::native::backglass::media_installation {
namespace {
namespace fs = std::filesystem;
namespace ini = maintenance::detail;

void eraseEmptyBackglassSection(std::string &bytes) {
    for (size_t at = 0; at < bytes.size();) {
        const auto end = bytes.find('\n', at);
        const auto next = end == std::string::npos ? bytes.size() : end + 1;
        auto line = ini::trim(std::string_view(bytes).substr(at, next - at));
        const bool bom = at == 0 && line.substr(0, 3) == "\xEF\xBB\xBF";
        if (bom) line.remove_prefix(3);
        if (ini::lower(std::string(line)) == "[kikigadget.backglass]") {
            size_t after = next;
            while (after < bytes.size() && std::isspace(static_cast<unsigned char>(bytes[after]))) ++after;
            // Leave comments and any unknown settings in their original section.
            if (after == bytes.size() || bytes[after] == '[') {
                bytes.erase(at + (bom ? 3 : 0), next - at - (bom ? 3 : 0));
                continue;
            }
        }
        at = next;
    }
}

bool migrateIni(const fs::path &path, std::wstring *error) {
    if (!companion_files::regularFile(path)) return true;
    std::string bytes;
    if (!ini::readSmallFile(path.wstring(), &bytes, error)) return false;
    const auto value = [&](const char *section, const char *key) {
        return wide(ini::locate(bytes, section, key).rawValue);
    };
    const auto remember = [&](const fs::path &media, const Source &source) {
        return !companion_files::regularFile(media) || catalog().contains(media.wstring()) ||
            catalog().record(media.wstring(), source, error);
    };
    for (const auto *key : {"TopperVideo", "TopperImage"}) {
        const auto source = value("Plugin.Kiki", (std::string(key) + "Source").c_str());
        const auto row = value("Plugin.Kiki", (std::string(key) + "CatalogSource").c_str());
        const fs::path media(value("Plugin.Kiki", key));
        if ((!source.empty() || !row.empty()) && !media.empty() &&
            !remember(media.is_absolute() ? media : path.parent_path() / media, {source, row})) return false;
    }
    // Old B2S records already have a fingerprint. Never associate a replacement
    // backglass with a stale legacy identity simply because its name is unchanged.
    const fs::path name(value("KikiGadget.Backglass", "FileName"));
    const auto expected = value("KikiGadget.Backglass", "SHA256");
    if (!name.empty() && name == name.filename() && !expected.empty()) {
        const auto media = path.parent_path() / name;
        std::string actual;
        if (update::sha256File(media.wstring(), &actual) && wide(actual) == expected &&
            !remember(media, {value("KikiGadget.Backglass", "Source"),
                              value("KikiGadget.Backglass", "CatalogSource")})) return false;
    }
    const auto before = bytes;
    const auto erase = [&](const char *section, const char *key) {
        const auto found = ini::locate(bytes, section, key);
        for (auto line = found.keyLines.rbegin(); line != found.keyLines.rend(); ++line)
            bytes.erase(line->first, line->second - line->first);
    };
    for (const auto *key : {"TopperVideoSource", "TopperVideoCatalogSource", "TopperImageSource", "TopperImageCatalogSource"})
        erase("Plugin.Kiki", key);
    for (const auto *key : {"Source", "CatalogSource", "FileName", "SHA256"})
        erase("KikiGadget.Backglass", key);
    eraseEmptyBackglassSection(bytes);
    return bytes == before || ini::writeReplacement(path.wstring(), bytes, error);
}
}

bool migrateLegacySources(const std::wstring &table, std::wstring *error) {
    if (table.empty()) return true;
    for (const auto mode : {companion_files::Mode::PerTable, companion_files::Mode::Shared})
        if (!migrateIni(companion_files::namedPath(table, companion_files::Kind::Ini, mode), error)) return false;
    if (error) error->clear();
    return true;
}
} // namespace kiki::native::backglass::media_installation
