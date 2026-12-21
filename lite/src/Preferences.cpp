#include "Preferences.h"
#include "Staging.h"
#include "core/Json.h"

#include <algorithm>
#include <fstream>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace kiki::lite {
namespace {
using native::json::Value;
constexpr std::size_t maxBytes = 4 * 1024 * 1024;

// Use the running image, even when started by a shortcut with a different
// working directory. Never silently create a second settings location.
} // namespace
fs::path executablePath() {
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const auto size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!size || size >= buffer.size()) return {};
    buffer.resize(size);
    return fs::path(buffer);
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size);
    if (!size || _NSGetExecutablePath(buffer.data(), &size)) return {};
    std::error_code ec;
    auto path = fs::canonical(buffer.data(), ec);
    return ec ? fs::path{} : path;
#else
    std::error_code ec;
    return fs::read_symlink("/proc/self/exe", ec);
#endif
}

namespace {
fs::path applicationFolder() {
    auto folder = executablePath().parent_path();
#ifdef __APPLE__
    // Keep portable data outside the signed application bundle.
    if (folder.filename() == "MacOS" && folder.parent_path().filename() == "Contents" &&
        folder.parent_path().parent_path().extension() == ".app")
        return folder.parent_path().parent_path().parent_path();
#endif
    return folder;
}

} // namespace

// Re-read before saving so that updates to VPX never discard other sections.
// A damaged file or newer schema must survive opening an older build.
bool readSettings(const fs::path &file, Value &doc) {
    if (!file.is_absolute()) return false;
    std::error_code ec;
    const auto status = fs::symlink_status(file, ec);
    if (status.type() == fs::file_type::not_found &&
        (!ec || ec == std::errc::no_such_file_or_directory)) {
        doc = Value(Value::Object{{"schemaVersion", Value(native::json::Number{"1"})}});
        return true;
    }
    if (ec || !fs::is_regular_file(status)) return false;
    const auto size = fs::file_size(file, ec);
    if (ec || !size || size > maxBytes) return false;
    std::ifstream input(file, std::ios::binary);
    std::string data(static_cast<std::size_t>(size), '\0');
    if (!input.read(data.data(), data.size()) || input.peek() != EOF ||
        !native::json::parse(data, &doc, nullptr, maxBytes)) return false;
    const auto *version = doc.find("schemaVersion");
    const auto *vpx = doc.find("visualPinball");
    return version && version->isNumber() && version->numberToken() == "1" &&
           (!vpx || vpx->isObject());
}

namespace {
std::string storedPath(const fs::path &folder, const fs::path &path) {
    // A VPX installation carried inside the portable folder moves with it.
    // Unrelated installations keep their absolute locations when Lite moves.
    const auto relative = path.lexically_relative(folder);
    const auto &stored = !relative.empty() && *relative.begin() != ".." ? relative : path;
    return native::utf8(io::name(stored));
}

fs::path restoredPath(const fs::path &folder, const Value *field) {
    if (!field || !field->isString() || field->string().empty() ||
        field->string().find('\0') != std::string::npos) return {};
    auto path = io::path(native::wide(field->string()));
    if (path.is_absolute()) return path;
    if (path.empty() || path.has_root_path() || std::find(path.begin(), path.end(), "..") != path.end())
        return {};
    return path == "." ? folder : folder / path;
}
} // namespace

fs::path preferenceFile() {
    const auto folder = applicationFolder();
    return folder.is_absolute() ? folder / settingsName : fs::path{};
}

Minimize minimizePreference(const fs::path &file) {
    Value doc;
    if (readSettings(file,doc)) {
        const auto *value = doc.find("minimizePreference");
        if (value && value->isString()) {
            if (value->string() == "taskbar") return Minimize::Taskbar;
            if (value->string() == "tray") return Minimize::Tray;
        }
    }
    return Minimize::Ask;
}

bool saveMinimizePreference(const fs::path &file, Minimize choice) {
    Value doc;
    if (choice == Minimize::Ask || !readSettings(file,doc)) return false;
    auto root = doc.object();
    root["minimizePreference"] = Value(std::string(choice == Minimize::Tray ? "tray" : "taskbar"));
    return writeSettings(file,std::move(root));
}

bool loadSelection(const fs::path &file, Installation &host) {
    Value doc;
    if (!readSettings(file, doc)) return false;
    const auto *vpx = doc.find("visualPinball");
    if (!vpx) return false;
    const auto executable = restoredPath(file.parent_path(), vpx->find("executable"));
    const auto tables = restoredPath(file.parent_path(), vpx->find("tablesFolder"));
    std::wstring ignored;
    if (executable.empty() || tables.empty() || !inspectHost(executable, host, ignored)) return false;
    host.tables = tables;
    return true;
}

bool saveSelection(const fs::path &file, const Installation &host) {
    if (!host.executable.is_absolute() || !host.tables.is_absolute()) return false;
    Value doc;
    if (!readSettings(file, doc)) return false;
    const auto folder = file.parent_path();
    const auto executable = storedPath(folder, host.executable);
    const auto tables = storedPath(folder, host.tables);
    if (executable.empty() || tables.empty()) return false;
    auto root = doc.object();
    auto vpx = root["visualPinball"].object();
    vpx["executable"] = Value(executable);
    vpx["tablesFolder"] = Value(tables);
    root["visualPinball"] = Value(std::move(vpx));
    return writeSettings(file, std::move(root));
}

std::vector<Table> savedGames(const fs::path &file) {
    Value doc;
    if (!readSettings(file, doc)) return {};
    const auto *games = doc.find("games");
    if (!games || !games->isArray()) return {};
    std::vector<Table> result;
    for (const auto &row : games->array()) {
        Table game;
        game.rom = restoredPath(file.parent_path(), row.find("rom"));
        game.vpx = restoredPath(file.parent_path(), row.find("table"));
        const auto field = [&](const char *key) {
            const auto *value = row.find(key);
            return value && value->isString() ? value->string() : std::string{};
        };
        game.profile = field("profile");
        if (game.profile.empty() || game.rom.empty()) continue;
        if (row.find("folder")) {
            game.folder = restoredPath(file.parent_path(),row.find("folder"));
            game.platform = field("platform");
            game.binary = field("binary");
            game.stateName = field("state");
            if (game.folder.empty() || !validLaunchInfo(game) ||
                (!game.vpx.empty() && (game.vpx.parent_path() != game.folder ||
                    !io::equalCase(io::name(game.vpx.extension()),L".vpx")))) continue;
        } else {
            game.folder = game.vpx.parent_path();
            if (game.folder.empty() || game.rom.parent_path() != game.folder / "kiki/images" ||
                game.rom.extension() != ".zip" || game.vpx.extension() != ".vpx") continue;
        }
        result.push_back(std::move(game));
    }
    return result;
}

bool rememberGame(const fs::path &file, const Table &game) {
    Value doc;
    if (!readSettings(file, doc) || !game.rom.is_absolute() || !game.folder.is_absolute() ||
        (!game.vpx.empty() && game.vpx.parent_path() != game.folder) ||
        !validLaunchInfo(game)) return false;
    const auto *list = doc.find("games");
    if (list && !list->isArray()) return false;
    auto games = list ? list->array() : Value::Array{};
    const auto folder = file.parent_path();
    std::erase_if(games, [&](const Value &row) {
        const auto *profile = row.find("profile");
        return (profile && profile->isString() && profile->string().starts_with(game.gameId()+"/")) ||
               restoredPath(folder, row.find("rom")) == game.rom;
    });
    Value::Object entry{
        {"folder",Value(storedPath(folder,game.folder))}, {"rom",Value(storedPath(folder,game.rom))},
        {"profile",Value(game.profile)}, {"platform",Value(game.platform)},
        {"state",Value(game.stateName)}, {"binary",Value(game.binary)}};
    if (!game.vpx.empty()) entry["table"] = Value(storedPath(folder,game.vpx));
    games.insert(games.begin(),Value(std::move(entry)));
    auto root = doc.object();
    root["games"] = Value(std::move(games));
    return writeSettings(file, std::move(root));
}

bool writeSettings(const fs::path &file, Value::Object root) {
    const auto folder = file.parent_path();
    const auto data = native::json::encode(Value(std::move(root))) + "\n";
    if (data.size() > maxBytes) return false;

    Staging stage;
    std::wstring ignored;
    if (!stage.begin(folder, ignored)) return false;
    const auto staged = stage.path() / settingsName;
    {
        io::File output;
        if (!output.create(io::name(staged)) || !output.write(data.data(), data.size()) ||
            !output.flush()) return false;
    }
    std::error_code ec;
    fs::rename(staged, file, ec);
    return !ec;
}
} // namespace kiki::lite
