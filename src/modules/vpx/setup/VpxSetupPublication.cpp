#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "VpxSetup.h"

#include "VpxSetupDetail.h"
#include "modules/game_import/package/Package.h"
#include "platform/ImportFile.h"
#include "../../../core/ProductEdition.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>

namespace fs = std::filesystem;

namespace kiki::native::vpxsetup {

bool detail::equalFiles(const fs::path &left, const fs::path &right) {
    std::error_code failure;
    const auto size = fs::file_size(left, failure);
    if (failure || fs::file_size(right, failure) != size || failure) return false;
    std::ifstream a(left, std::ios::binary), b(right, std::ios::binary);
    if (!a || !b) return false;
    std::array<char, 32768> x, y;
    for (auto remaining = size; remaining;) {
        const auto count = std::min<std::uintmax_t>(remaining, x.size());
        if (!a.read(x.data(), count) || !b.read(y.data(), count) ||
            !std::equal(x.begin(), x.begin() + count, y.begin())) return false;
        remaining -= count;
    }
    return true;
}

using detail::equalFiles;
namespace {

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

struct PublishedFile {
    fs::path destination;
    fs::path rollback;
    bool keepBackup = false;
};

// Removes a file this transaction wrote; true when it is gone.
bool removeCreated(const fs::path &path) {
    std::error_code failure;
    return fs::remove(path, failure) || !fs::exists(fs::symlink_status(path, failure));
}

// True when every previous file is back in place and every file this
// transaction created is gone.
bool rollback(const std::vector<PublishedFile> &published) {
    bool restored = true;
    for (auto item = published.rbegin(); item != published.rend(); ++item) {
        if (!removeCreated(item->destination)) restored = false;
        if (!item->rollback.empty() && !io::publishNew(item->rollback, item->destination))
            restored = false;
    }
    return restored;
}

// beforeRename, when given, is asked once a copy is staged and immediately
// before the first rename; restored turns false when this file's own
// rollback fails.
bool publishFile(const fs::path &source, const fs::path &destination,
                 const std::wstring &transactionId,
                 std::vector<PublishedFile> *published,
                 std::wstring *error,
                 const std::function<bool()> &beforeRename = {},
                 bool *restored = nullptr) {
    std::error_code failure;
    fs::create_directories(destination.parent_path(), failure);
    if (failure) {
        setError(error, L"Cannot create " + io::name(destination.parent_path()) +
                            L".");
        return false;
    }
    // Repair replaces damaged bytes; identical loaded DLLs need no replacement.
    if (fs::is_regular_file(destination, failure) &&
        equalFiles(source, destination))
        return true;
    const fs::path staged = destination.parent_path() /
        io::path(io::name(destination.filename()) + L"." + transactionId + L".kiki-new");
    const fs::path rollbackFile = fs::is_regular_file(destination, failure)
        ? destination.parent_path() /
              io::path(io::name(destination.filename()) + L"." + transactionId +
               L".kiki-old")
        : fs::path();
    if (fs::exists(staged, failure) ||
        (!rollbackFile.empty() && fs::exists(rollbackFile, failure))) {
        setError(error, L"A setup transaction file already exists beside " +
                            io::name(destination) + L".");
        return false;
    }
    fs::copy_file(source, staged, fs::copy_options::none, failure);
    if (failure) {
        if (!removeCreated(staged) && restored) *restored = false;
        setError(error, L"Cannot stage " + io::name(destination) + L".");
        return false;
    }
    if (beforeRename && !beforeRename()) {
        if (!removeCreated(staged) && restored) *restored = false;
        setError(error, L"The installation stopped before any plugin file changed.");
        return false;
    }
    if (!rollbackFile.empty() &&
        !io::publishNew(destination, rollbackFile)) {
        const auto reason = io::lastError();
        if (!removeCreated(staged) && restored) *restored = false;
        setError(error, L"Cannot prepare " + io::name(destination) + L": " +
                            reason);
        return false;
    }
    if (!io::publishNew(staged, destination)) {
        const auto reason = io::lastError();
        if (!rollbackFile.empty() && !io::publishNew(rollbackFile, destination) && restored)
            *restored = false;
        if (!removeCreated(staged) && restored) *restored = false;
        setError(error, L"Cannot install " + io::name(destination) + L": " +
                            reason);
        return false;
    }
    published->push_back({destination, rollbackFile});
    return true;
}

struct PackageFile {
    fs::path source;
    fs::path relative;
};

bool collectPackageFiles(const fs::path &root,
                         std::vector<PackageFile> *files,
                         std::wstring *error) {
    std::error_code failure;
    if (!fs::is_directory(root, failure)) {
        setError(error, L"The verified setup package is missing " +
                            io::name(root.filename()) + L".");
        return false;
    }
    for (fs::recursive_directory_iterator iterator(root, failure), end;
         iterator != end; iterator.increment(failure)) {
        if (failure) break;
        const fs::directory_entry &entry = *iterator;
        if (entry.is_symlink(failure) ||
            (!entry.is_directory(failure) && !entry.is_regular_file(failure))) {
            setError(error, L"The verified setup package has an unexpected entry in " +
                                io::name(root) + L".");
            return false;
        }
        if (entry.is_regular_file(failure)) {
            const fs::path relative = fs::relative(entry.path(), root, failure);
            if (failure || relative.empty()) {
                setError(error, L"The verified setup package has an invalid path in " +
                                    io::name(root) + L".");
                return false;
            }
            files->push_back({entry.path(), relative});
        }
    }
    if (failure) {
        setError(error, L"The verified setup package could not be read at " +
                            io::name(root) + L".");
        return false;
    }
    if (files->empty()) {
        setError(error, L"The verified setup package has no files in " +
                            io::name(root) + L".");
        return false;
    }
    std::sort(files->begin(), files->end(),
              [](const PackageFile &left, const PackageFile &right) {
                  return left.relative.generic_string() <
                         right.relative.generic_string();
              });
    return true;
}

#ifdef _WIN32
bool redirection(const fs::path &path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
}

// A junction at any level can redirect a repair outside the selected host.
fs::path firstRedirection(const fs::path &folder) {
    for (auto parent = folder; !parent.empty();) {
        if (redirection(parent)) return parent;
        if (parent == parent.root_path()) break;
        parent = parent.parent_path();
    }
    std::error_code failure;
    if (!fs::is_directory(folder, failure)) return {};
    for (fs::recursive_directory_iterator it(folder, failure), end; !failure && it != end; it.increment(failure)) {
        if (redirection(it->path())) return it->path();
    }
    return failure ? folder : fs::path();
}

bool matchesReceipt(const fs::path &file, const detail::ManifestFile &entry) {
    package::FileDigests digest;
    return package::hashFile(file.wstring(), &digest, nullptr) && digest.sha256 == entry.digest;
}

bool publicInstallation(const fs::path &destination, const fs::path &incoming,
                        const detail::Inventory &receipt) {
    const auto marker = destination / L"KIKI_CHANNEL";
    std::error_code ec;
    if (fs::exists(marker, ec) && fs::file_size(marker, ec) != 0) {
        std::ifstream input(marker);
        std::string channel, extra;
        return (input >> channel) && channel == kiki::product::edition.channel && !(input >> extra) && input.eof();
    }
    // A missing marker can be repaired with the previous channel receipt
    // and a surviving component. An explicit foreign marker always wins.
    const auto channel = receipt.find("kiki_channel");
    const auto plugin = receipt.find(kiki::product::edition.plugin);
    const auto runtime = receipt.find(kiki::product::runtime);
    return !ec && channel != receipt.end() && plugin != receipt.end() && runtime != receipt.end() &&
           matchesReceipt(incoming / L"KIKI_CHANNEL", channel->second) &&
           (matchesReceipt(destination / kiki::product::edition.widePlugin, plugin->second) ||
            matchesReceipt(destination / kiki::product::wideRuntime, runtime->second));
}

// A mapped image can allow a rename while refusing deletion. Check the
// affected library itself, including when VPX was started outside Gadget.
bool canReplaceLibrary(const fs::path &path, std::wstring *error) {
    if (_wcsicmp(path.extension().c_str(), L".dll")) return true;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        setError(error, L"Close Visual Pinball and any running games, then try again. Cannot replace " +
                        path.wstring() + L": " + io::lastError());
        return false;
    }
    CloseHandle(file);
    return true;
}

bool validateExtractedRoot(const fs::path &root, std::wstring *error) {
    std::error_code failure;
    std::set<std::wstring> found;
    for (const fs::directory_entry &entry :
         fs::directory_iterator(root, failure)) {
        std::wstring name = entry.path().filename().wstring();
        std::transform(name.begin(), name.end(), name.begin(),
                       [](wchar_t character) { return std::towlower(character); });
        if (failure || entry.is_symlink(failure) ||
            !entry.is_directory(failure) ||
            (name != L"kiki" && name != L"docs")) {
            setError(error, L"The staged setup package has an unexpected top-level entry.");
            return false;
        }
        found.insert(name);
    }
    if (failure || found != std::set<std::wstring>{L"docs", L"kiki"}) {
        setError(error, L"The staged setup package roots are incomplete.");
        return false;
    }
    return true;
}

#endif
}  // namespace

#ifdef _WIN32
void cleanDeferredFiles(const std::wstring &vpx, const std::wstring &config) {
    if (vpx.empty() || config.empty()) return;
    const auto root = (fs::path(vpx).parent_path() / L"plugins/kiki").lexically_normal();
    std::vector<wchar_t> keys(32768);
    if (!GetPrivateProfileStringW(L"plugin-cleanup", nullptr, L"", keys.data(),
                                  static_cast<DWORD>(keys.size()), config.c_str()) ||
        !firstRedirection(root).empty()) return;
    for (const wchar_t *key = keys.data(); *key; key += wcslen(key) + 1) {
        const fs::path path(key);
        const auto relative = path.lexically_relative(root);
        if (path != path.lexically_normal() || relative.empty() || relative.is_absolute() ||
            *relative.begin() == L".." || path.extension() != L".kiki-old" ||
            path.filename().wstring().find(L':') != std::wstring::npos) continue;
        wchar_t expected[66]{};
        GetPrivateProfileStringW(L"plugin-cleanup", key, L"", expected, 66, config.c_str());
        package::FileDigests digest;
        std::error_code ec;
        if ((!fs::exists(path, ec) && !ec) || (fs::is_regular_file(path, ec) && !ec &&
            package::hashFile(path.wstring(), &digest, nullptr) && wide(digest.sha256) == expected &&
            fs::remove(path, ec)))
            WritePrivateProfileStringW(L"plugin-cleanup", key, nullptr, config.c_str());
    }
}

bool publishInitialInstall(const std::wstring &extractedRoot,
                           const std::wstring &vpxExecutable,
                           const std::wstring &transactionId,
                           bool force,
                           std::wstring *error,
                           std::vector<std::wstring> *changedFiles,
                           std::vector<std::wstring> *deferredCleanup) {
    (void)force; // Repair and update both replace only bytes that differ.
    if (deferredCleanup) deferredCleanup->clear();
    if (!regularFile(vpxExecutable) || transactionId.empty()) {
        setError(error, L"The VPX setup destination is invalid.");
        return false;
    }
    if (changedFiles) changedFiles->clear();
    const fs::path root(extractedRoot);
    std::vector<PackageFile> documentationFiles;
    if (!validateExtractedRoot(root, error) ||
        !collectPackageFiles(root / L"docs", &documentationFiles, error))
        return false;
    const auto destination = fs::path(vpxExecutable).parent_path() / L"plugins" / L"kiki";
    return detail::publishPluginFiles(root, destination, transactionId,
        [&] { return inspect(vpxExecutable).ready(); }, error, changedFiles, deferredCleanup);
}
#endif

bool detail::publishPluginFiles(const fs::path &root, const fs::path &destination,
                                const std::wstring &transactionId,
                                const std::function<bool()> &verifyInstalled,
                                std::wstring *error, std::vector<std::wstring> *changedFiles,
                                std::vector<std::wstring> *deferredCleanup, const PublishOptions &options) {
    if (options.restored) *options.restored = true;
    const auto undo = [&](const std::vector<PublishedFile> &published) {
        const bool restored = rollback(published);
        if (options.restored) *options.restored = restored;
    };
    std::vector<PackageFile> pluginFiles;
    if (transactionId.empty() || transactionId.find_first_of(L"\\/:") != transactionId.npos ||
        transactionId.find(L'\0') != transactionId.npos) {
        setError(error, L"Invalid plugin transaction name.");
        return false;
    }
    if (!collectPackageFiles(root / "kiki", &pluginFiles, error)) return false;
    std::vector<std::wstring> packageProblems;
    constexpr bool exactPackage = true;
    if (!detail::verifyPackageManifest(root / L"kiki", &packageProblems, exactPackage)) {
        setError(error,
                 L"The setup package does not contain one matched plugin, runtime, and graphics set: " +
                     (packageProblems.empty() ? L"manifest verification failed"
                                              : packageProblems.front()));
        return false;
    }
    std::vector<PublishedFile> published;
    bool replaceEmptyConfig = false;
#ifdef _WIN32
    // Nothing is written through a junction or link: not the folder itself,
    // nothing below it, whichever proof accepts the folder.
    if (const auto redirected = firstRedirection(destination); !redirected.empty()) {
        setError(error, L"The installation folder contains a redirected path: " + io::name(redirected) +
                            L". Nothing was changed.");
        return false;
    }
    // An old receipt is evidence for retirement, never a prerequisite for
    // repairing a Public installation with an intact channel marker.
    std::vector<fs::path> retiredLibraries;
    std::vector<PackageFile> setAside;
    const bool repairable = kiki::product::edition.publicUpdates && !options.acceptExisting;
    std::error_code probe;
    const bool exists = fs::exists(destination, probe);
    const bool populated = exists && !fs::is_empty(destination, probe);
    Inventory receipt;
    if (populated && repairable && !readManifest(destination, receipt)) receipt.clear();
    if (probe || (populated && !(options.acceptExisting ? options.acceptExisting(destination)
        : repairable ? publicInstallation(destination, root / L"kiki", receipt)
                     : verifyPackageManifest(destination, &packageProblems, true, nullptr, true)))) {
        setError(error, L"Preserve the existing installation. Choose a separate VPX installation for this package.");
        return false;
    }
    if (populated && !options.acceptExisting) {
        std::vector<PackageFile> previous;
        if (!collectPackageFiles(destination, &previous, error)) return false;
        const auto lower = [](const fs::path &path) {
            std::wstring name = path.generic_wstring();
            for (auto &character : name)
                if (character >= L'A' && character <= L'Z') character = wchar_t(character - L'A' + L'a');
            return name;
        };
        std::set<std::wstring> shipped;
        for (const PackageFile &file : pluginFiles) shipped.insert(lower(file.relative));
        for (const PackageFile &file : previous) {
            const auto name = lower(file.relative);
            if (name == L"plugin.cfg") {
                if (repairable && shipped.count(name) && fs::file_size(file.source, probe) == 0 && !probe) {
                    replaceEmptyConfig = true;
                    setAside.push_back(file);
                }
                continue;
            }
            const bool incoming = shipped.count(name) != 0;
            if (!repairable) {
                if (!incoming) retiredLibraries.push_back(file.source);
                continue;
            }
            // Identical DLLs can stay loaded. Never delete an unrecognized
            // extra or a local override merely because it has a known name.
            if (incoming && equalFiles(file.source, root / L"kiki" / file.relative)) continue;
            if (!canReplaceLibrary(file.source, error)) return false;
            const auto listed = receipt.find(utf8(name));
            if (name != L"sha256sums" && (listed == receipt.end() || !matchesReceipt(file.source, listed->second)))
                setAside.push_back(file);
            else if (!incoming) retiredLibraries.push_back(file.source);
        }
    }
#endif
    std::error_code configError;
    const bool preserveConfig = !replaceEmptyConfig && fs::is_regular_file(destination / "plugin.cfg", configError);
    // Only the local configuration can differ from the signed package.
    struct TemporaryManifest {
        fs::path path;
        ~TemporaryManifest() {
            if (path.empty()) return;
            std::error_code ignored;
            fs::remove(path, ignored);
        }
    } preservedManifest;
    TemporaryManifest migratedConfig;
    if (preserveConfig) {
        auto config = destination / "plugin.cfg";
#ifdef _WIN32
        // Keep all local settings, line endings and comments. Only change the
        // VPX library binding, and publish it in the same transaction as the DLLs.
        if (regularFile((root / "kiki" / kiki::product::edition.plugin).wstring())) {
            std::ifstream input(config,std::ios::binary);
            std::string bytes((std::istreambuf_iterator<char>(input)),{});
            const std::regex section(R"(^[ \t]*\[libraries\])",std::regex::icase);
            const std::regex binding(R"rx(^[ \t]*windows\.x64[ \t]*=[ \t]*"?(plugin-kiki\.dll)"?[ \t\r]*(?:[;#].*)?$)rx",
                                     std::regex::icase);
            bool libraries = false, modified = false;
            for (size_t pos=0; pos<bytes.size();) {
                const auto end = bytes.find('\n',pos);
                const auto line = bytes.substr(pos,end-pos);
                const auto start = line.find_first_not_of(" \t");
                if (start != std::string::npos && line[start] == '[')
                    libraries = std::regex_search(line,section);
                std::smatch match;
                if (libraries && std::regex_match(line,match,binding)) {
                    bytes.replace(pos+match.position(1),match.length(1),kiki::product::edition.plugin);
                    modified = true;
                }
                if (end == std::string::npos) break;
                pos = end+1;
            }
            if (modified) {
                const auto path = (options.scratch.empty() ? root : options.scratch) / "migrated-plugin.cfg";
                io::File file;
                if (!file.create(io::name(path)) || !file.write(bytes.data(),bytes.size()) || !file.flush()) {
                    setError(error,L"Could not stage the VPX library setting.");
                    return false;
                }
                config = migratedConfig.path = path;
            }
        }
#endif
        package::FileDigests digests;
        if (!package::hashFile(io::name(config), &digests, error)) return false;
        const fs::path candidate = (options.scratch.empty() ? root : options.scratch) / L"preserved-config-manifest";
        std::error_code stagingError;
        if (fs::exists(candidate, stagingError) || stagingError) {
            setError(error, L"A preserved configuration manifest already exists in staging.");
            return false;
        }
        preservedManifest.path = candidate;
        std::ifstream input(root / L"kiki" / L"SHA256SUMS", std::ios::binary);
        std::ofstream output(candidate, std::ios::binary);
        std::string line;
        bool foundConfig = false;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.size() >= 67 && io::equalCase(wide(line.substr(66)), L"plugin.cfg")) {
                line.replace(0, 64, digests.sha256);
                foundConfig = true;
            }
            output << line << '\n';
        }
        if (!foundConfig) output << digests.sha256 << "  plugin.cfg\n";
        output.close();
        if (!input.eof() || !output) {
            setError(error, L"Cannot stage the manifest for the preserved plugin configuration.");
            return false;
        }
    }
    // Asked once, after the comparison and copy of the first file that changes.
    bool asked = false;
    const std::function<bool()> beforeRename = [&] {
        if (asked || !options.beforeChange) return true;
        asked = true;
        return options.beforeChange();
    };
    bool fileRestored = true;
#ifdef _WIN32
    if (!setAside.empty()) {
        // Keep unowned files on the same volume, outside VPX's plugins tree.
        // A unique directory and exclusive renames protect old recoveries.
        const auto parent = destination.parent_path();
        const auto base = (_wcsicmp(parent.filename().c_str(), L"plugins") ? parent : parent.parent_path()) /
                          L"Kiki-Recovery";
        static std::atomic<unsigned> counter{0};
        const auto recovery = base / (std::to_wstring(GetCurrentProcessId()) + L"-" +
                                      std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(++counter));
        std::error_code ec;
        if (redirection(base) || !fs::create_directories(recovery, ec) || !beforeRename()) {
            setError(error, L"Cannot safely set aside the existing files in " + recovery.wstring());
            return false;
        }
        for (const auto &file : setAside) {
            const auto saved = recovery / file.relative;
            fs::create_directories(saved.parent_path(), ec);
            if (ec || !io::publishNew(file.source, saved)) {
                undo(published);
                setError(error, L"Cannot set aside " + file.source.wstring() + L". Close Visual Pinball and try again.");
                return false;
            }
            published.push_back({file.source, saved, true});
        }
    }
#endif
    for (const PackageFile &file : pluginFiles) {
        if (preserveConfig && file.relative == L"plugin.cfg" && migratedConfig.path.empty()) continue;
        const fs::path source = !migratedConfig.path.empty() && file.relative == L"plugin.cfg"
            ? migratedConfig.path : !preservedManifest.path.empty() && file.relative == L"SHA256SUMS"
            ? preservedManifest.path : file.source;
        if (!publishFile(source, destination / file.relative,
                         transactionId, &published, error, beforeRename, &fileRestored)) {
            undo(published);
            if (options.restored && !fileRestored) *options.restored = false;
            return false;
        }
    }
#ifdef _WIN32
    for (const auto &path : retiredLibraries) {
        const fs::path saved = path.wstring() + L"." + transactionId + L".kiki-old";
        std::error_code failure;
        if (!beforeRename() || fs::exists(saved, failure) || failure ||
            !MoveFileExW(path.c_str(), saved.c_str(), MOVEFILE_WRITE_THROUGH)) {
            undo(published);
            setError(error, L"Cannot retire a file of the previous installation: " + path.wstring());
            return false;
        }
        published.push_back({path, saved, false});
    }
#endif
    bool verified = true;
#ifdef _WIN32
    if (repairable) verified = detail::verifyPackageManifest(destination, nullptr);
#endif
    if (!verified || !verifyInstalled()) {
        undo(published);
        setError(error, L"The installed VPX support did not pass its readiness check.");
        return false;
    }
    std::error_code failure;
    for (const PublishedFile &file : published) {
        if (file.rollback.empty() || file.keepBackup) continue;
        fs::remove(file.rollback, failure);
        if (failure) {
            // The verified installation is committed. A mapped DLL can be
            // renamed but cannot be deleted until its last process exits.
            if (deferredCleanup) deferredCleanup->push_back(io::name(file.rollback));
        }
    }
#ifdef _WIN32
    // Folders that held only retired files go with them. A folder that still
    // holds anything, a deferred rollback file included, stays.
    for (const auto &path : retiredLibraries)
        for (fs::path folder = path.lexically_relative(destination).parent_path(); !folder.empty();
             folder = folder.parent_path())
            if (!fs::remove(destination / folder, failure)) break;
#endif
    if (changedFiles)
        for (const PublishedFile &file : published)
            changedFiles->push_back(io::name(file.destination));
    if (error) error->clear();
    return true;
}

#ifdef _WIN32
bool installedPackageMatches(const std::wstring &extractedRoot,
                             const std::wstring &vpxExecutable) {
    if (!regularFile(vpxExecutable)) return false;
    const fs::path root(extractedRoot);
    std::vector<PackageFile> pluginFiles, documentationFiles;
    if (!validateExtractedRoot(root, nullptr) ||
        !collectPackageFiles(root / L"kiki", &pluginFiles, nullptr) ||
        !collectPackageFiles(root / L"docs", &documentationFiles, nullptr))
        return false;
    const fs::path vpxRoot = fs::path(vpxExecutable).parent_path();
    const fs::path destination = vpxRoot / L"plugins" / L"kiki";
    if (!detail::verifyPackageManifest(root / L"kiki", nullptr, true) ||
        !firstRedirection(destination).empty() ||
        !detail::verifyPackageManifest(destination, nullptr, true, nullptr, true)) return false;
    for (const PackageFile &file : pluginFiles) {
        if (file.relative == L"plugin.cfg") {
            std::error_code ec;
            if (!fs::file_size(destination / file.relative, ec) || ec) return false;
            continue;
        }
        if (file.relative == L"SHA256SUMS") continue;
        if (!equalFiles(file.source, destination / file.relative)) return false;
    }
    return inspect(vpxExecutable).ready();
}

#endif
}  // namespace kiki::native::vpxsetup
