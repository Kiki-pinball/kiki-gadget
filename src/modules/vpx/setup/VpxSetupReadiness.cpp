#include "VpxSetup.h"

#include "VpxSetupDetail.h"
#include "modules/game_import/package/Package.h"
#include "platform/ImportFile.h"
#ifdef _WIN32
#include "../../runtime/loading/MachineLibraryNames.h"
#include "platform/windows/FileRevision.h"
#else
#include "core/ProductEdition.h"
#endif

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>

namespace fs = std::filesystem;

namespace kiki::native::vpxsetup {
namespace {

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    return value;
}

constexpr const char *kRequiredManifestFiles[] = {
    "VPX_VERSION",
#ifdef _WIN32
    "libEGL.dll",
    "libGLESv2.dll",
#endif
    "assets/kikicontroller.vbs",
};

bool hexadecimalDigest(const std::string &value) {
    return value.size() == 64 &&
        std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return (character >= '0' && character <= '9') ||
                   (character >= 'a' && character <= 'f') ||
                   (character >= 'A' && character <= 'F');
        });
}

bool validRelativePackagePath(const std::string &name) {
    if (name.empty() || name.front() == '/' ||
        name.find('\\') != std::string::npos ||
        name.find(':') != std::string::npos)
        return false;
    size_t begin = 0;
    while (begin < name.size()) {
        const size_t end = name.find('/', begin);
        const std::string component = name.substr(
            begin, end == std::string::npos ? std::string::npos : end - begin);
        if (component.empty() || component == "." || component == "..")
            return false;
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return true;
}

std::wstring widen(const std::string &value) {
    return std::wstring(value.begin(), value.end());
}

}  // namespace

bool detail::readManifest(const fs::path &pluginDirectory, Inventory &expected,
                          std::vector<std::wstring> *problems) {
    expected.clear();
    const fs::path manifest = pluginDirectory / "SHA256SUMS";
    std::ifstream input(manifest, std::ios::binary);
    if (!input) {
        if (problems) problems->push_back(L"SHA256SUMS is missing");
        return false;
    }
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line.size() < 67 || line.substr(64, 2) != "  " ||
            !hexadecimalDigest(line.substr(0, 64))) {
            if (problems) problems->push_back(L"SHA256SUMS is malformed");
            return false;
        }
        const std::string name = line.substr(66);
        if (!validRelativePackagePath(name) || name.find('\0') != std::string::npos) {
            if (problems)
                problems->push_back(L"SHA256SUMS contains an invalid file name");
            return false;
        }
        const auto normalized = lower(name);
        // An edition with a larger inventory lists its further executables
        // here like every other file; they are hashed below all the same.
        if (!kiki::product::edition.largerPluginInventory && (normalized.rfind("systems/", 0) == 0 ||
            ((fs::path(normalized).extension() == ".dll" || fs::path(normalized).extension() == ".so" ||
              fs::path(normalized).extension() == ".dylib") &&
             normalized != kiki::product::edition.plugin && normalized != kiki::product::runtime &&
             normalized != "libegl.dll" && normalized != "libglesv2.dll"))) {
            if (problems) problems->push_back(L"Unexpected executable in the desktop package.");
            return false;
        }
        if (!expected.emplace(lower(name),
                              ManifestFile{name,
                                           lower(line.substr(0, 64))}).second) {
            if (problems)
                problems->push_back(L"SHA256SUMS contains duplicate files");
            return false;
        }
    }
    if (!input.eof()) {
        if (problems) problems->push_back(L"SHA256SUMS could not be read");
        return false;
    }
    return true;
}

bool detail::verifyPackageManifest(const fs::path &pluginDirectory,
                                   std::vector<std::wstring> *problems,
                                   bool requireExactInventory,
                                   std::set<std::string> *managedFiles,
                                   bool allowModifiedConfig,
                                   const std::function<void(const std::wstring &,size_t,size_t)> &onFile) {
    Inventory expected;
    if (!readManifest(pluginDirectory, expected, problems)) return false;
    // A fresh installation can check the entire staged directory. An audit
    // of an existing installation must allow local configuration and files.
    if (requireExactInventory) {
        std::error_code ec;
        fs::recursive_directory_iterator it(pluginDirectory, ec), end;
        while (!ec && it != end) {
            const auto status = it->symlink_status(ec);
            if (ec) break;
            if (!fs::is_directory(status)) {
                const auto file = it->path().lexically_relative(pluginDirectory).generic_string();
                const auto record = expected.find(lower(file));
                if (!fs::is_regular_file(status) || (file != "SHA256SUMS" &&
                    (record == expected.end() || record->second.name != file))) {
                    if (problems) problems->push_back(L"Unexpected plugin file " + wide(file));
                    return false;
                }
            }
            it.increment(ec);
        }
        if (ec) {
            if (problems) problems->push_back(L"Cannot check the plugin package contents.");
            return false;
        }
    }
    std::ifstream hostSeries(pluginDirectory / "VPX_VERSION");
    std::string series, extra;
    bool matched = (hostSeries >> series) && series == "10.9" && !(hostSeries >> extra);
    if (!matched && problems)
        problems->push_back(L"This Kiki plugin package does not declare support for Visual Pinball 10.9.");
    size_t completed=0;
    for (const auto &[key, file] : expected) {
        if(onFile)onFile(wide(file.name),completed,expected.size());
        ++completed;
        if (allowModifiedConfig && key == "plugin.cfg") continue;
        const auto path = pluginDirectory / io::path(wide(file.name));
        package::FileDigests actual;
        if (!package::hashFile(
                io::name(path),
                &actual, nullptr) || actual.sha256 != file.digest) {
            if (problems)
                problems->push_back(widen(file.name) +
                                    L" differs from the installed package");
            matched = false;
        }
    }
    std::ifstream channelFile(pluginDirectory / "KIKI_CHANNEL");
    std::string channel, trailing;
    if (!(channelFile >> channel) || channel != kiki::product::edition.channel || (channelFile >> trailing) ||
        !expected.count("kiki_channel") || !expected.count(kiki::product::edition.plugin) ||
        !expected.count(kiki::product::runtime)) {
        if (problems) problems->push_back(L"SHA256SUMS must list one matched plugin and emulator.");
        matched = false;
    }
    for (const char *required : kRequiredManifestFiles) {
        const auto found = expected.find(lower(required));
        if (found == expected.end()) {
            if (problems)
                problems->push_back(widen(required) +
                                    L" is not recorded in SHA256SUMS");
            matched = false;
        }
    }
    if (matched && managedFiles) {
        managedFiles->clear();
        for (const auto &entry : expected) managedFiles->insert(entry.second.name);
    }
    return matched;
}

#ifdef _WIN32
namespace {

struct VerifiedFile {
    fs::path path;
    std::optional<FileRevision> revision;
};

bool unchanged(const std::vector<VerifiedFile> &files) {
    return !files.empty() && std::all_of(files.begin(), files.end(), [](const auto &file) {
        return file.revision && fileRevision(file.path) == file.revision;
    });
}

Readiness inspectPackage(const std::wstring &vpxExecutable,
                         std::vector<VerifiedFile> *verified) {
    Readiness result;
    result.pluginDirectory = pluginDirectory(vpxExecutable);
    result.controllerScript = joinPath(joinPath(result.pluginDirectory,
                                                 L"assets"),
                                       L"kikicontroller.vbs");
    const auto *pluginName = machine_libraries::pluginName(result.pluginDirectory);
    const auto *runtimeName = machine_libraries::runtime;
    result.plugin = regularFile(joinPath(result.pluginDirectory,pluginName));
    result.runtime = regularFile(joinPath(result.pluginDirectory,runtimeName));
    result.egl = regularFile(joinPath(result.pluginDirectory, L"libEGL.dll"));
    result.gles = regularFile(joinPath(result.pluginDirectory,
                                       L"libGLESv2.dll"));
    result.controller = regularFile(result.controllerScript);
    result.packageManifest = regularFile(joinPath(result.pluginDirectory,
                                                   L"SHA256SUMS"));
    // Readiness is an existence/compatibility check, never a package audit.
    // Installation uses detail::verifyPackageManifest separately.
    if (verified) {
        for (const auto &name : {pluginName, L"libEGL.dll", L"libGLESv2.dll", L"assets/kikicontroller.vbs"}) {
            const auto path = fs::path(result.pluginDirectory) / name;
            verified->push_back({path, fileRevision(path)});
        }
        const fs::path runtime = joinPath(result.pluginDirectory, runtimeName);
        verified->push_back({runtime, fileRevision(runtime)});
    }
    return result;
}

} // namespace

std::wstring pluginDirectory(const std::wstring &vpxExecutable) {
    return joinPath(joinPath(directoryOf(vpxExecutable), L"plugins"), L"kiki");
}

Readiness inspect(const std::wstring &vpxExecutable) {
    return inspectPackage(vpxExecutable, nullptr);
}

Readiness inspectCached(const std::wstring &vpxExecutable) {
    struct Entry { Readiness readiness; std::vector<VerifiedFile> files; };
    static std::mutex mutex;
    static std::map<std::wstring, Entry> cache;
    auto key = fs::path(pluginDirectory(vpxExecutable)).lexically_normal().wstring();
    std::transform(key.begin(), key.end(), key.begin(), std::towlower);
    Entry previous;
    {
        std::lock_guard lock(mutex);
        const auto found = cache.find(key);
        if (found != cache.end()) previous = found->second;
    }
    if (previous.readiness.ready() && unchanged(previous.files)) return previous.readiness;
    Entry current;
    current.readiness = inspectPackage(vpxExecutable, &current.files);
    const bool stable = current.readiness.ready() && unchanged(current.files);
    {
        std::lock_guard lock(mutex);
        cache.erase(key);
        if (stable) {
            if (cache.size() >= 16) cache.erase(cache.begin());
            cache.emplace(key, current);
        }
    }
    return current.readiness;
}

bool guidedSetupRequiresSupportInstallation(const Readiness &readiness) {
    return !readiness.ready();
}

bool validateInitialArchive(const std::vector<zip::ArchiveMember> &members,
                            std::wstring *error) {
    bool plugin = false, runtime = false, egl = false, gles = false;
    bool manifest = false, controller = false;
    bool legacyScriptsLayout = false;
    const bool extended = kiki::product::edition.largerPluginInventory;
    std::set<std::string> roots;
    std::set<std::string> names;
    for (const auto &member : members) {
        std::string name = lower(member.name);
        std::replace(name.begin(), name.end(), '\\', '/');
        while (!name.empty() && name.back() == '/') name.pop_back();
        if (name.empty()) continue;
        if (!validRelativePackagePath(name)) {
            setError(error, L"The setup package contains an unsafe path: " +
                                widen(member.name));
            return false;
        }
        const size_t slash = name.find('/');
        const std::string root = slash == std::string::npos
            ? name : name.substr(0, slash);
        if (root == "scripts") {
            legacyScriptsLayout = true;
            continue;
        }
        // Game helpers in extended packages stay outside the plugin directory.
        const bool helper = extended && root == "gamesupport";
        if (root != "kiki" && root != "docs" && !helper) {
            setError(error, L"The setup package contains an unexpected top-level entry.");
            return false;
        }
        if (!helper) roots.insert(root);
        if (!member.directory && slash == std::string::npos) {
            setError(error, L"The setup package contains an unexpected root file.");
            return false;
        }
        if (!names.insert(name).second) {
            setError(error, L"The setup package contains duplicate entries.");
            return false;
        }
        const std::string pluginEntry = std::string("kiki/") + kiki::product::edition.plugin;
        const std::string runtimeEntry = std::string("kiki/") + kiki::product::runtime;
        plugin |= name == pluginEntry;
        runtime |= name == runtimeEntry;
        // Additional DLLs under kiki/ must still be listed and hashed in the
        // edition's manifest. A public install keeps its smaller allowlist.
        const bool extraLibrary = name.size() >= 4 && name.compare(name.size()-4,4,".dll") == 0 &&
            name != runtimeEntry && name != pluginEntry &&
            name != "kiki/libegl.dll" && name != "kiki/libglesv2.dll";
        if (!(extended && (root == "kiki" || helper)) &&
            (name.rfind("kiki/systems/",0) == 0 || extraLibrary)) {
            setError(error, L"Choose a package matching this Kiki runtime.");
            return false;
        }
        egl |= name == "kiki/libegl.dll";
        gles |= name == "kiki/libglesv2.dll";
        manifest |= name == "kiki/sha256sums";
        controller |= name == "kiki/assets/kikicontroller.vbs";
    }
    if (legacyScriptsLayout) {
        setError(error,
                 L"This support package uses the older scripts/kikicontroller.vbs layout. Gadget now expects kiki/assets/kikicontroller.vbs and a docs folder. No files were changed.");
        return false;
    }
    if (roots != std::set<std::string>{"docs", "kiki"}) {
        setError(error, L"The setup package roots are incomplete.");
        return false;
    }
    if (!plugin || !runtime || !egl || !gles || !manifest ||
        !controller) {
        setError(error, L"The setup package is missing the plugin, runtime sidecars, package manifest, or plugin-owned controller loader.");
        return false;
    }
    if (error) error->clear();
    return true;
}

std::wstring packageProblemsMessage(const Readiness &readiness) {
    std::wstring result;
    for (const std::wstring &problem : readiness.packageProblems) {
        if (!result.empty()) result += L"; ";
        result += problem;
    }
    return result;
}

#endif
}  // namespace kiki::native::vpxsetup
