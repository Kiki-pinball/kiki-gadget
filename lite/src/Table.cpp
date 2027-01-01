#include "Staging.h"
#include "modules/game_import/images/CardSupport.h"
#include "Progress.h"
#include "modules/game_library/inspection/RootInspectionDetail.h"
#include "Strings.h"
#include "Starter.h"

#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/game_import/extraction/RomSetInstallation.h"
#include "modules/game_import/package/SidxIdentity.h"
#include "modules/game_library/stern/SternReleaseCatalog.h"
#include "modules/vpx/companion_files/StarterSettings.h"

#include <algorithm>
#include <cctype>

namespace kiki::lite {
namespace {
using namespace native;
using Identity = rom_set_install::Result;

bool sameImage(const Image &row, const Identity &game) {
    return io::equalCase(stern::imageGameDirectory(row), wide(game.gameDirectory)) &&
           row.platform == wide(game.platform);
}

const Image *catalogImage(const Identity &game) {
    const Image *fallback = nullptr;
    for (const auto &choice : downloads()) {
        const auto &image = *choice.image;
        if (!sameImage(image, game)) continue;
        if (package::dottedVersionsMatch(game.version, utf8(image.version))) return &image;
        if (!fallback || fallback->profileId.empty()) fallback = &image;
    }
    return fallback;
}

bool validName(const std::wstring &name) {
    if (name.empty() || name.size() > 140 || name.front() == L' ' ||
        name != stern::windowsSafeFolderName(name) ||
        std::any_of(name.begin(), name.end(), [](wchar_t c) { return c < 32; })) return false;
    auto stem = name.substr(0, name.find(L'.'));
    std::transform(stem.begin(), stem.end(), stem.begin(), std::towupper);
    return stem != L"CON" && stem != L"PRN" && stem != L"AUX" && stem != L"NUL" &&
        !(stem.size() == 4 && (stem.starts_with(L"COM") || stem.starts_with(L"LPT")) &&
          stem[3] >= L'0' && stem[3] <= L'9');
}

bool availableName(const fs::path &tables, const std::wstring &title, std::wstring &error) {
    if (!validName(title)) {
        error = strings::invalidTableName;
        return false;
    }
    return unused(tables / io::path(title), error);
}

bool setProfile(const Identity &game, const Image *image, Table &out, std::wstring &error) {
    // Stern directory names and Kiki profile names are not interchangeable.
    // Keep the detected version even if it is newer than the catalog.
    const bool spike2 = game.platform == "spike2";
    std::string id = spike2 ? rom_set::spike2ProfileGame(game.gameDirectory, game.gameId)
                            : image ? utf8(image->gameId) : game.gameDirectory;
    std::string version = game.version;
    if (!spike2 && image && !image->profileId.empty()) {
        const auto profile = utf8(image->profileId);
        const auto slash = profile.find('/');
        id = profile.substr(0, slash);
        if (slash != std::string::npos && package::dottedVersionsMatch(version, profile.substr(slash + 1))) {
            version = profile.substr(slash + 1);
            out.catalogProfile = true;
        }
    }
    if (id.empty() || id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") !=
            std::string::npos || !package::dottedVersionsMatch(version, version)) {
        error = strings::invalidGame;
        return false;
    }
    std::transform(id.begin(), id.end(), id.begin(), [](unsigned char c) { return std::toupper(c); });
    out.profile = id + "/" + version;
    out.platform = game.platform;
    out.stateName = game.gameId + "-" + game.version;
    std::transform(out.stateName.begin(), out.stateName.end(), out.stateName.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return true;
}

bool planTable(const Installation &host, const Request &request, const Identity &game,
               Table &out, std::string &setName, std::wstring &error) {
    if (request.source == Source::Download && (!sameImage(*request.download, game) ||
        !package::dottedVersionsMatch(game.version, utf8(request.download->version)))) {
        error = strings::wrongCard;
        return false;
    }
    const Image *image = game.platform == "spike2" && !request.name.empty() ? nullptr : catalogImage(game);
    auto title = request.name;
    if (title.empty()) title = image ? suggestedName(*image) : wide(game.gameDirectory) + strings::fallbackTableSuffix;
    if (!availableName(host.tables, title, error)) return false;
    out.folder = host.tables / io::path(title);

    if (!setProfile(game, image, out, error)) return false;
    auto id = out.gameId();
    const auto version = out.profile.substr(id.size()+1);
    if (setName.empty() && !rom_set::installationName(game.gameDirectory, id, version, &setName)) {
        error = strings::invalidGame;
        return false;
    }
    out.rom = out.folder / (game.platform == "spike2" ? "pinmame/roms" : "kiki/images") / io::path(wide(setName) + L".zip");
    out.vpx = out.folder / io::path(title + L".vpx");
    if (!validLaunchInfo(out)) { error = strings::invalidGame; return false; }
    return true;
}

bool writeStarter(const fs::path &directory, const Table &table, Layout layout, std::wstring &error) {
    std::string script(starter::script);
    script.replace(script.find("@PROFILE@"), 9, table.profile);
    auto settings = companion_files::starterIniFor(layout);
    std::replace(settings.begin(), settings.end(), '\\', '/');
    std::string display(starter::layout);
    if (layout == Layout::Nixie && !companion_files::convertScvToNix(starter::layout, &display, &error))
        return false;
    const auto write = [&](const char *extension, const void *data, std::size_t size) {
        auto file = directory / table.vpx.filename();
        file.replace_extension(extension);
        io::File output;
        if (output.create(io::name(file)) && output.write(data, size) && output.flush()) return true;
        error = strings::cannotCreate + io::name(file.filename()) + L". " + io::lastError();
        return false;
    };
    return write(layout == Layout::Nixie ? ".nix" : ".scv", display.data(), display.size()) &&
           write(".vpx", starter::table, sizeof(starter::table)) &&
           write(".vbs", script.data(), script.size()) && write(".ini", settings.data(), settings.size());
}
} // namespace

bool validLaunchInfo(const Table &game) {
    const auto id = game.gameId();
    const auto &state = game.stateName;
    if (id.empty() || id.size() >= game.profile.size() ||
        id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") != std::string::npos ||
        !card::supports(game.platform) ||
        state.empty() || state == "." || state == ".." ||
        state.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-.") != std::string::npos)
        return false;
    const auto version = game.profile.substr(id.size()+1);
    if (!package::dottedVersionsMatch(version, version)) return false;
    if (game.binary.empty()) return io::equalCase(io::name(game.rom.extension()), L".zip");
    if (game.binary == "games/game") return true;
    if (!game.binary.starts_with("games/") || !game.binary.ends_with("/game") ||
        game.binary.size() <= 11) return false;
    const auto title = game.binary.substr(6, game.binary.size()-11);
    return title != "." && title != ".." && title.find_first_of("/\\:") == std::string::npos &&
           title.find('\0') == std::string::npos;
}

std::vector<Table> findGames(const fs::path &selected, Task &task) {
    std::vector<Table> games;
    std::error_code ec;
    if (!selected.is_absolute()) return games;
    const bool singleZip = fs::is_regular_file(selected,ec);
    if (singleZip ? !io::equalCase(io::name(selected.extension()),L".zip")
                  : !fs::is_directory(selected,ec)) return games;
    auto folder = singleZip ? selected.parent_path() : selected;
    if (folder.filename().empty() && folder.has_relative_path()) folder = folder.parent_path();
    auto table = folder;
    const auto images = [](const fs::path &p) {
        const auto leaf = io::name(p.filename());
        const auto parent = io::name(p.parent_path().filename());
        return (io::equalCase(leaf, L"images") && io::equalCase(parent, L"kiki")) ||
               (io::equalCase(leaf, L"roms") && io::equalCase(parent, L"pinmame"));
    };
    if (images(folder)) table = folder.parent_path().parent_path();
    else if (images(folder.parent_path())) table = folder.parent_path().parent_path().parent_path();
    else if (io::equalCase(io::name(folder.filename()),L"kiki") &&
             fs::is_directory(folder/"images",ec)) table = folder.parent_path();

    // Only examine the chosen root, its immediate entries and the standard
    // Gadget storage directory. Never walk the entire VPX library.
    std::vector<fs::path> candidates, tables;
    auto examine = [&](const fs::path &path) {
        if (fs::is_directory(path/"games/spk/index",ec)) candidates.push_back(path);
        else if (io::equalCase(io::name(path.extension()),L".zip") &&
                 fs::is_regular_file(path,ec)) candidates.push_back(path);
    };
    if (singleZip) candidates.push_back(selected);
    else examine(folder);
    if (candidates.empty()) {
        for (auto dir : {folder,table/"kiki/images",table/"pinmame/roms"}) {
            for (fs::directory_iterator it(dir,ec),end; !ec && it!=end; it.increment(ec)) {
                if (task.cancelled) return {};
                examine(it->path());
            }
            if (images(folder) || images(folder.parent_path())) break;
        }
    }
    for (fs::directory_iterator it(table,ec),end; !ec && it!=end; it.increment(ec)) {
        if (io::equalCase(io::name(it->path().extension()),L".vpx") && it->is_regular_file(ec))
            tables.push_back(it->path());
    }
    std::sort(candidates.begin(), candidates.end());
    std::size_t checked = 0;
    for (const auto &path : candidates) {
        if (!task.report(progress::span(0,99,checked,candidates.size()),strings::checkingSource,
                         progress::files(checked+1,candidates.size(),io::name(path.filename()))))
            return {};
        ++checked;
        const bool zip = fs::is_regular_file(path,ec);
        const auto root = zip
            ? inspect::detail::inspectRomSetRoot(io::name(path),inspect::InspectionDepth::Identity)
            : inspect::detail::inspectExtractedRoot(io::name(path),inspect::InspectionDepth::Identity);
        if (root.layoutStatus != "complete" || root.identity.gameId.empty() ||
            root.runtime.gameBinary.empty()) continue;
        Identity game;
        game.gameId = root.identity.gameId;
        game.version = root.identity.version;
        game.gameDirectory = root.identity.titleDirectory;
        game.platform = root.runtime.platform;
        Table item;
        item.folder = table;
        item.rom = path;
        if (!zip) item.binary = root.runtime.gameBinary;
        std::wstring why;
        const auto *image = game.platform == "spike2" ? nullptr : catalogImage(game);
        if (!setProfile(game, image, item, why) || !validLaunchInfo(item)) continue;
        if (tables.size() == 1) item.vpx = tables.front();
        else for (const auto &vpx : tables)
            if (vpx.stem() == path.stem() || vpx.stem() == table.filename()) {
                item.vpx = vpx;
                break;
            }
        games.push_back(std::move(item));
    }
    return games;
}

const std::vector<Choice> &downloads() {
    static const auto rows = [] {
        auto choices = game_download::planDownloadChoices(stern::sdImageCatalog(), {});
        std::erase_if(choices, [](const Choice &choice) {
            const auto &row = *choice.image;
            return !stern::supportsSdImage(row.platform, row.secure) || !row.bytes ||
                   row.sha1Hex.size() != 40 || !row.url.starts_with(
                       L"https://" + std::wstring(game_download::kDownloadHost) + L"/file/gamecode/");
        });
        return choices;
    }();
    return rows;
}

std::wstring suggestedName(const Image &image) {
    const auto name = game_download::folderDisplayName(image);
    const auto match = stern::matchRelease(name);
    if (match.exact && match.release) return stern::folderName(*match.release);
    return stern::windowsSafeFolderName(name);
}

bool addGame(const Installation &host, const Request &request, Table &result, Task &task,
             std::wstring &error, CardTransfer &transfer) {
    error.clear();
    result = {};
    std::error_code ec;
    auto proposed = request.name;
    if (request.source == Source::Download) {
        const auto &choices = downloads();
        if (std::none_of(choices.begin(), choices.end(), [&](const auto &c) { return c.image == request.download; })) {
            error = strings::selectCard;
            return false;
        }
        if (card::hasReader && request.download->secure && !fs::is_regular_file(request.key, ec)) {
            error = strings::selectKey;
            return false;
        }
        if (proposed.empty()) proposed = suggestedName(*request.download);
    }
    // Reject a known collision before fetching or expanding a large SD card.
    // The exclusive rename at the end also covers names taken during import.
    if (!proposed.empty() && !availableName(host.tables, proposed, error)) return false;
    if (!task.report(0, strings::checkingSource)) { error = strings::cancelled; return false; }
    if (host.tables.is_absolute() && !fs::exists(host.tables, ec) && !ec &&
        !fs::create_directory(host.tables, ec)) {
        error = strings::tablesError;
        return false;
    }
    Staging stage;
    if (!stage.begin(host.tables, error)) return false;
    const auto directory = stage.path() / "table";
    const auto images = directory / "kiki" / "images";
    if (!fs::create_directories(images, ec) || !fs::create_directory(directory / "kiki" / "states", ec)) {
        error = strings::gameFolderError + wide(ec.message());
        return false;
    }
    fs::path input = request.file;
    if (request.source == Source::Download) {
        input = stage.path() / "card.zip";
        if (!transfer(*request.download, input, task, error)) return false;
    } else if (!fs::is_regular_file(input, ec)) {
        error = strings::missingFile;
        return false;
    }
    const unsigned start = request.source == Source::Download ? 40 : 0;
    const auto sourceName=request.source==Source::Download ?
        request.download->title+L" "+request.download->version : io::name(input.filename());
    const auto progress = [&](const extract::Progress &p) {
        return task.report(start + p.percent * (97 - start) / 100, p.phase,
                           p.currentFile.empty() ? sourceName : p.currentFile);
    };
    Table table;
    const auto resolve = [&](const Identity &game, std::string *set, std::wstring *why) {
        return planTable(host, request, game, table, *set, *why);
    };
    Identity installed;
    if (request.source == Source::RomSet) {
        if (!rom_set_install::installPreparedSet(io::name(input), io::name(images), &installed,
                                                &error, progress, resolve, io::name(directory))) return false;
    } else if (!rom_set_install::installFromImage(io::name(input), io::name(images), &installed,
                                                 &error, progress, nullptr, nullptr, io::name(request.key), resolve, io::name(directory))) {
        return false;
    }
    if (!task.report(98, strings::creatingExample)) { error = strings::cancelled; return false; }
    if (!writeStarter(directory, table, host.layout, error) || !publish(directory, table.folder, task, error))
        return false;
    result = std::move(table);
    task.report(100, strings::createdProgress);
    return true;
}
} // namespace kiki::lite
