#include "platform/ImportFile.h"
#include "RomSetInstallation.h"
#include "RomSetStage.h"
#include "RawImageExtractionDetail.h"

#include "../archive/rom_set/RomSet.h"
#include "../archive/zip/ZipCard.h"
#include "../filesystem/ext/Ext.h"
#include "../filesystem/fat/Fat.h"
#include "../images/Image.h"
#include "../package/Package.h"
#include "../package/SidxIdentity.h"
#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string_view>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace kiki::native::rom_set_install {
using namespace stage;
namespace {

constexpr std::uint64_t kMaximumSidxBytes = 16 * 1024 * 1024;
constexpr std::size_t kElfHeadBytes = 64 * 1024;
// vfat's default mount (umask 022) shows boot files as rwxr-xr-x.
constexpr std::uint16_t kBootFileMode = 0100755;
constexpr std::uint16_t kDirectoryMode = 0040755;
constexpr std::uint16_t kScratchDirectoryMode = 0041777;

// One member of the set: an ext entry, a boot (FAT) file or a directory the
// layout needs and the card does not have.
struct Planned {
    std::string name;
    const ext::Volume *volume = nullptr;
    ext::ListEntry entry;
    std::wstring bootFile;
};

bool openVolume(ext::Volume *volume, const std::wstring &image,
                const image::Partition *partition,
                ext::RandomAccessSource *source, std::wstring *error) {
    return source ? volume->open(*source, error)
                  : volume->open(image, partition->firstLba * 512,
                                 partition->sectorCount * 512, error);
}

// The same identity Gadget reads from an extracted root: the one versioned
// package index under spk/index and the game executable's platform.
bool identify(const ext::Volume &game, const std::string &gameDirectory,
              Result *result, std::wstring *error) {
    std::vector<ext::ListEntry> folder;
    if (!game.list("/" + gameDirectory, false, &folder, error)) return false;
    const auto executable = std::find_if(
        folder.begin(), folder.end(), [](const ext::ListEntry &entry) {
            return entry.name == "game" && entry.kind == 'f';
        });
    if (executable == folder.end()) {
        setError(error, L"The card's game folder has no game executable.");
        return false;
    }
    std::vector<std::uint8_t> head;
    package::ElfIdentity elf;
    if (!game.readHead(*executable, kElfHeadBytes, &head, error) ||
        !package::inspectElfHead(head, executable->size, &elf, error))
        return false;
    result->platform = elf.platform;
    if (!card::supports(elf.platform)) {
        setError(error, L"This game cannot be installed as a ROM set. Detected platform: " +
                            wide(elf.platform) + L".");
        return false;
    }

    std::vector<ext::ListEntry> index;
    if (!game.list("/spk/index", false, &index, error)) return false;
    std::vector<std::string> names;
    for (const auto &entry : index)
        if (entry.kind == 'f') names.push_back(entry.name);
    std::string name, reason;
    if (!package::selectGameIndex(names, &name, &reason)) {
        setError(error, wide(reason));
        return false;
    }
    if (elf.platform == "spike2") {
        std::string directory;
        const auto hint = package::versionedIndexHint(name, &directory);
        if (hint.valid && directory == gameDirectory) {
            result->gameId = hint.gameId;
            result->version = hint.version;
            return true;
        }
    }
    const auto sidx = std::find_if(index.begin(), index.end(),
        [&](const auto &entry) { return entry.name == name; });
    if (sidx == index.end() || sidx->size > kMaximumSidxBytes) {
        setError(error, L"The game index is unreadable or too large: " + wide(name));
        return false;
    }
    std::vector<std::uint8_t> bytes;
    package::SidxHeader header;
    if (!game.readAll(*sidx, &bytes, error) ||
        !package::parseSidx(bytes, &header, nullptr, error))
        return false;
    const auto identity = package::resolveSidxIdentity(name, header, &reason);
    if (!identity.valid) {
        setError(error, wide(reason));
        return false;
    }
    if (header.name != gameDirectory) {
        setError(error, L"The SD image contains the game folder " + wide(gameDirectory) +
                        L", but its index names " + wide(header.name) +
                        L". Select the original image for one game.");
        return false;
    }
    result->gameId = identity.gameId;
    result->version = identity.version;
    return true;
}

std::string parentOf(const std::string &name) {
    const std::size_t slash = name.rfind('/');
    return slash == std::string::npos ? std::string() : name.substr(0, slash);
}

// Resolves "." and ".." in a '/'-separated member name, never above top.
std::string normalized(const std::string &name, const std::string &top) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= name.size(); ++i) {
        if (i < name.size() && name[i] != '/') continue;
        const std::string part = name.substr(start, i - start);
        start = i + 1;
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            if (parts.size() > 1) parts.pop_back();
            continue;
        }
        parts.push_back(part);
    }
    std::string result = parts.empty() ? top : std::string();
    for (const std::string &part : parts) result += (result.empty() ? "" : "/") + part;
    return result;
}

// Read each referenced system directory once. The VPMU names are the
// loader's sonames, while ext stores most of them as relative links.
bool planSystemFiles(const ext::Volume &root, std::vector<Planned> *below,
                     std::wstring *error) {
    std::map<std::string, std::vector<ext::ListEntry>> folders;
    for (const auto *name : rom_set::kSpike2RootFiles) {
        std::string current = name;
        for (unsigned hop = 0; hop < 16 && current.size() > 5; ++hop) {
            const auto path = current.substr(4); // remove "root"
            const auto folder = parentOf(path);
            auto [it, added] = folders.try_emplace(folder);
            if (added && !root.list(folder, false, &it->second, error)) return false;
            const auto &entries = it->second;
            const auto file = std::find_if(entries.begin(), entries.end(),
                [&](const auto &entry) { return entry.path == path; });
            if (file == entries.end()) break;
            if (file->kind == 'f') {
                below->push_back({name, &root, *file, {}});
                break;
            }
            if (file->kind != 'l' || file->linkTarget.empty()) break;
            const auto &link = file->linkTarget;
            current = normalized(link.front() == '/' ? "root" + link
                                                      : parentOf(current) + "/" + link, "root");
        }
        if (std::string_view(name) == rom_set::kSpike2Loader && (below->empty() ||
            below->back().name != name || !below->back().entry.size)) {
            setError(error, L"The card has no SPIKE 2 loader.");
            return false;
        }
    }
    return true;
}

// Kiki overlays the state namespaces with the game's writable state, so they
// must be directories. A card may link one elsewhere (/tmp -> /var/tmp ->
// /var/volatile/tmp); like an extracted root, the set then holds a directory
// with a copy of what the link finally names, or an empty one when that is
// missing. All other links stay links.
void materializeNamespaceLinks(std::vector<Planned> *below, const std::string &rootName) {
    std::map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < below->size(); ++i) index[(*below)[i].name] = i;
    struct Replacement {
        std::size_t link;
        std::string target;  // empty when the link names no directory
        bool scratch;
    };
    std::vector<Replacement> replacements;
    for (const char *name : rom_set::kMutableNamespaces) {
        const std::string path = rootName + "/" + name;
        const auto found = index.find(path);
        if (found == index.end() || (*below)[found->second].entry.kind != 'l') continue;
        std::string current = path;
        std::string target;
        for (unsigned hop = 0; hop < 16; ++hop) {
            const auto step = index.find(current);
            if (step == index.end()) break;
            const Planned &item = (*below)[step->second];
            if (item.entry.kind == 'd') {
                target = current;
                break;
            }
            if (item.entry.kind != 'l') break;
            const std::string &link = item.entry.linkTarget;
            current = normalized(link.rfind('/', 0) == 0 ? rootName + link
                                                         : parentOf(current) + "/" + link,
                                 rootName);
        }
        const std::string_view leaf(name);
        replacements.push_back({found->second, target,
                                leaf.size() >= 3 && leaf.substr(leaf.size() - 3) == "tmp"});
    }
    std::vector<Planned> copies;
    for (const Replacement &replacement : replacements) {
        Planned &directory = (*below)[replacement.link];
        directory.volume = nullptr;
        directory.entry.kind = 'd';
        directory.entry.linkTarget.clear();
        directory.entry.size = 0;
        if (replacement.target.empty()) {
            directory.entry.mode = replacement.scratch ? kScratchDirectoryMode : kDirectoryMode;
            continue;
        }
        directory.entry.mode = (*below)[index[replacement.target]].entry.mode;
        const std::string prefix = replacement.target + "/";
        for (const Planned &item : *below)
            if (item.name.rfind(prefix, 0) == 0) {
                Planned copy = item;
                copy.name = directory.name + "/" + item.name.substr(prefix.size());
                copies.push_back(std::move(copy));
            }
    }
    below->insert(below->end(), copies.begin(), copies.end());
}

}  // namespace

bool installFromImage(const std::wstring &image,
                      const std::wstring &defaultDirectory, Result *result,
                      std::wstring *error,
                      const extract::ProgressCallback &progress,
                      std::wstring *keptImage, const Result *expected,
                      const std::wstring &keyPath,
                      const SetNameResolver &resolveName, const std::wstring &tableDirectory) {
    auto imagesDirectory = defaultDirectory;
    if (result) *result = {};
    if (error) error->clear();
    Result installed;
    std::error_code ec;
    if (!fs::is_directory(io::path(imagesDirectory), ec)) {
        setError(error, L"The ROM folder does not exist: " + imagesDirectory);
        return false;
    }
    const auto report = [&](unsigned percent, const std::wstring &phase,
                            const std::wstring &file) {
        if (!progress || progress({std::min(percent, 100U), phase, file})) return true;
        setError(error, L"ROM set installation was cancelled.");
        return false;
    };

    TemporaryImage expanded;
    image::CardSource sourceImage(image);
    image::Inventory inventory;
    std::unique_ptr<zip::CardImage> archive;
    unsigned writeStart = 1;
    bool useTemporaryFile = false;
    if (extract::detail::zipPath(io::path(image))) {
        std::vector<zip::ImageMember> images;
        if (!zip::inspectImageMembers(image, &images, error)) return false;
        if (images.size() != 1) {
            setError(error, L"Select a ZIP containing exactly one SD-card image.");
            return false;
        }
        useTemporaryFile = !zip::canStreamCard(images.front().size, images.front().stored);
        if (!useTemporaryFile) archive = std::make_unique<zip::CardImage>();
    }
    if (archive) {
        if (!archive->open(image, [&](std::uint64_t done, std::uint64_t total, const std::string &member) {
                const auto percent = static_cast<unsigned>(done * 35 / total);
                writeStart = percent + 1;
                return report(percent, L"Reading the SD-card image", wide(member));
            }, error)) return false;
        sourceImage.stream = archive.get();
    }
    if (!useTemporaryFile && !image::inspectRawImage(sourceImage, &inventory, error)) return false;
    // Encrypted card readers require a real file, also retained for a key retry.
    if (useTemporaryFile || (archive && inventory.encrypted)) {
        if (inventory.encrypted && !card::readable(true, error)) return false;
        const auto candidate = io::path(imagesDirectory) /
            (".kiki-set-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".raw");
        if (fs::exists(candidate, ec) || ec) {
            setError(error, L"Cannot reserve a temporary SD-card image.");
            return false;
        }
        zip::ExtractResult unpacked;
        if (!zip::extractSingleImage(
                image, io::name(candidate), &unpacked, error,
                [&](std::uint64_t done, std::uint64_t total, const std::string &member) {
                    return report(writeStart + (total ? static_cast<unsigned>(done * 15 / total) : 0),
                                  L"Expanding the SD-card image", wide(member));
                }))
            return false;
        expanded.path = io::name(candidate);
        sourceImage = image::CardSource(expanded.path);
        archive.reset();
        writeStart += 15;
        if (!image::inspectRawImage(sourceImage, &inventory, error)) return false;
    }
    if (!report(writeStart, L"Identifying the game", io::name(io::path(image).filename())))
        return false;

    // Only encrypted cards may need another attempt with a different key.
    const auto retryWithKey = [&] {
        if (keptImage && !expanded.path.empty()) {
            *keptImage = expanded.path;
            expanded.path.clear();
        }
        if (result) *result = installed;
        return false;
    };
    if (inventory.encrypted) {
        if (!card::readable(true, error)) return false;
        installed.platform = card::additional.platform;
        if (!card::ready(true, keyPath, error)) return retryWithKey();
    }
    const auto cardPlatform = installed.platform;
    extract::detail::PartitionSelection partitions;
    if (!extract::detail::identifyPartitions(sourceImage, inventory, keyPath, &partitions, error))
        return cardPlatform.empty() ? false : retryWithKey();
    installed.gameDirectory = partitions.gameDirectory;
    ext::Volume root, game;
    if (!openVolume(&root, sourceImage.path, partitions.root, partitions.rootSource, error) ||
        !openVolume(&game, sourceImage.path, partitions.game, partitions.gameSource, error) ||
        !identify(game, installed.gameDirectory, &installed, error)) {
        if (result) *result = installed;
        return false;
    }
    if (!cardPlatform.empty() && installed.platform != cardPlatform) {
        setError(error, L"The game executable does not match the encrypted card's platform.");
        return false;
    }
    if (expected && ((!expected->platform.empty() && expected->platform != installed.platform) ||
                     expected->gameId != installed.gameId ||
                     expected->version != installed.version ||
                     expected->gameDirectory != installed.gameDirectory)) {
        setError(error, L"This SD-card image is for a different game or version. Select the image matching " +
                        wide(expected->gameDirectory) + L" " + wide(expected->version) + L".");
        return false;
    }
    if (!selectTableFolder(tableDirectory, installed, imagesDirectory, error)) return false;
    if (!chooseName(&installed, imagesDirectory, resolveName, error)) return false;
    installed.vpmu = installed.platform == "spike2";
    const std::string rootName = rom_set::kRootDirectory;
    const std::string folder = "/" + installed.gameDirectory;
    std::vector<Planned> top, below;
    std::vector<ext::ListEntry> entries;
    if (!game.list(folder, true, &entries, error)) return false;
    for (const ext::ListEntry &entry : entries)
        top.push_back({entry.path.substr(folder.size() + 1), &game, entry, {}});
    if (installed.vpmu) {
        if (!planSystemFiles(root, &below, error)) return false;
    } else {
        if (!game.list("/", true, &entries, error)) return false;
        for (const ext::ListEntry &entry : entries)
            if (entry.path != folder && entry.path.rfind(folder + "/", 0) != 0)
                below.push_back({rootName + "/games" + entry.path, &game, entry, {}});
        if (!root.list("/", true, &entries, error)) return false;
        for (const ext::ListEntry &entry : entries)
            below.push_back({rootName + entry.path, &root, entry, {}});
    }
    std::vector<Planned> kernel;
    if (partitions.boot) {
        std::vector<fat::RootEntry> files;
        if (!fat::listRoot(sourceImage, partitions.boot->firstLba * 512,
                           partitions.boot->sectorCount * 512, &files, error))
            return false;
        // The kernel and device tree are root files; a folder such as one
        // Windows adds to a card it mounts is not part of the boot view.
        for (const fat::RootEntry &file : files) {
            if (file.directory) continue;
            Planned boot;
            boot.name = rootName + "/mnt/boot/" + utf8(file.name);
            boot.entry.kind = 'f';
            boot.entry.size = file.size;
            boot.entry.mode = kBootFileMode;
            boot.bootFile = file.name;
            if (!installed.vpmu) below.push_back(boot);
            if (io::equalCase(file.name, L"zImage")) {
                boot.name = std::string(rom_set::kBootDirectory) + "/zImage";
                kernel.push_back(boot);
            }
        }
    }
    if (installed.vpmu && (kernel.empty() || !kernel.front().entry.size)) {
        setError(error, L"The card has no boot/zImage.");
        return false;
    }
    if (!installed.vpmu) materializeNamespaceLinks(&below, rootName);
    // Directories the runtime and state seeding expect, as extraction makes
    // them, then any ancestor a listed member lacks.
    std::set<std::string> directories;
    for (const auto *list : {&top, &below})
        for (const Planned &item : *list)
            if (item.entry.kind == 'd') directories.insert(item.name);
    const auto ensure = [&](std::vector<Planned> *list, const std::string &name, std::uint16_t mode) {
        if (name.empty() || !directories.insert(name).second) return;
        Planned made;
        made.name = name;
        made.entry.kind = 'd';
        made.entry.mode = mode;
        list->push_back(made);
    };
    if (!installed.vpmu) for (const char *name : rom_set::kMutableNamespaces) {
        const std::string path = rootName + "/" + name;
        ensure(&below, path, path.size() >= 3 && path.compare(path.size() - 3, 3, "tmp") == 0
                                 ? kScratchDirectoryMode : kDirectoryMode);
    }
    for (auto *list : {&top, &below, &kernel})
        for (std::size_t i = 0; i < list->size(); ++i)
            for (std::string parent = parentOf((*list)[i].name); !parent.empty(); parent = parentOf(parent))
                ensure(list, parent, kDirectoryMode);
    const auto byName = [](const Planned &a, const Planned &b) { return a.name < b.name; };
    std::sort(top.begin(), top.end(), byName);
    std::sort(below.begin(), below.end(), byName);
    std::sort(kernel.begin(), kernel.end(), byName);

    std::uint64_t total = 0, archiveBytes = 1024;
    for (const auto *list : {&top, &below, &kernel})
        for (const Planned &item : *list) {
            archiveBytes += 256 + item.name.size() * 2 + item.entry.linkTarget.size();
            if (item.entry.kind == 'f') total += item.entry.size;
        }
    if (!checkSpace(imagesDirectory, total + archiveBytes, error)) return false;
    std::uint64_t done = 0;
    unsigned lastPercent = writeStart;
    const unsigned span = 98 - writeStart;
    const auto advance = [&](std::uint64_t bytes, const std::string &name) {
        done += bytes;
        const unsigned percent = writeStart + static_cast<unsigned>(total ? done * span / total : span);
        if (percent == lastPercent) return true;
        lastPercent = percent;
        return report(percent, L"Writing the ROM set", wide(name));
    };

    VerificationDirectory verification;
    if (!installed.vpmu && !verification.reserve(io::path(imagesDirectory), error)) return false;
    rom_set::Writer writer;
    const std::wstring verifying = installed.vpmu ? installed.setPath
        : io::name(verification.path / "set.kiki-verifying");
    if (!writer.create(verifying, error)) return false;
    for (const auto *list : {&top, &below, &kernel}) {
        for (const Planned &item : *list) {
            bool ok = true;
            switch (item.entry.kind) {
            case 'd':
                ok = writer.addDirectory(item.name, item.entry.mode, item.entry.modified, error);
                break;
            case 'l':
                ++installed.links;
                ok = writer.addSymlink(item.name, item.entry.linkTarget, item.entry.mode,
                                       item.entry.modified, error);
                break;
            case 'f':
                ++installed.files;
                installed.bytes += item.entry.size;
                ok = writer.addFile(
                    item.name, item.entry.size, item.entry.mode, item.entry.modified,
                    [&](const rom_set::ByteSink &sink, std::wstring *readError) {
                        const ext::ByteSink forward = [&](const std::uint8_t *data, std::size_t bytes) {
                            return sink(data, bytes) && advance(bytes, item.name);
                        };
                        if (item.volume) return item.volume->stream(item.entry, forward, readError);
                        std::uint64_t streamed = 0;
                        return fat::streamRootFile(sourceImage, partitions.boot->firstLba * 512,
                                                   partitions.boot->sectorCount * 512, item.bootFile,
                                                   forward, &streamed, readError);
                    },
                    error);
                break;
            default:
                // Device nodes, FIFOs and sockets: extraction skips them too.
                break;
            }
            if (!ok) return false;
        }
    }
    if (!writer.finish(error)) return false;
    if (installed.vpmu) {
        if (progress) progress({100, L"ROM set complete", wide(installed.setName)});
        if (result) *result = std::move(installed);
        return true;
    }
    TemporaryImage staged;
    staged.path = verifying;

    SetChecks checks;
    checks.full = !cardPlatform.empty() || static_cast<bool>(resolveName);
    if (!verifyAndPublish(staged.path, installed, progress, error, checks)) return false;
    staged.path.clear();
    if (result) *result = std::move(installed);
    return true;
}

}  // namespace kiki::native::rom_set_install
