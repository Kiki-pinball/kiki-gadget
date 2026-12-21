#include "ImageTools.h"
#include "ImageToolsDetail.h"

#include "CardAccess.h"
#include "../filesystem/fat/Fat.h"
#include "../package/SidxIdentity.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <iomanip>
#include <memory>
#include <sstream>

namespace kiki::native::imagetools {

bool detectPlatform(const std::wstring &imagePath, std::string *platform,
                    std::wstring *error) {
    using namespace detail;
    if (!platform) return false;
    image::Inventory inventory;
    if (!inspect(imagePath, &inventory, error)) return false;
    if (inventory.encrypted) {
        if (!card::readable(true, error)) {
            platform->clear();
            return false;
        }
        *platform = card::additional.platform;
        return true;
    }
    *platform = "spike2";
    for (const image::Partition &candidate : inventory.partitions) {
        if (candidate.fileSystem != image::FileSystem::Ext ||
            !ext::pathExists(imagePath, offset(candidate), bytes(candidate),
                             "/etc/init.d", true, nullptr))
            continue;
        std::vector<ext::ListEntry> entries;
        if (!ext::list(imagePath, offset(candidate), bytes(candidate),
                       "/spk/index", false, &entries, nullptr))
            break;
        for (const auto &entry : entries) {
            if (entry.kind != 'f' || !endsWith(entry.name, ".sidx")) continue;
            std::vector<std::uint8_t> raw;
            package::SidxHeader header;
            std::vector<package::SidxRecord> records;
            if (ext::readFile(imagePath, offset(candidate), bytes(candidate),
                              entry.path, &raw, nullptr) &&
                package::parseSidx(raw, &header, &records, nullptr) &&
                (header.packageType == "SPIKE1" ||
                 header.packageType == "SPIKE2")) {
                *platform = header.packageType == "SPIKE1" ? "spike1"
                                                            : "spike2";
                return true;
            }
        }
        break;
    }
    if (error) error->clear();
    return true;
}

namespace {

// Match the extraction flow by asking the selected reader to open each
// LUKS2 partition with the explicit key and keep the one whose ext root
// carries a "<title>/game" executable.
bool openDecryptedGamePartition(
    const std::wstring &imagePath, const image::Inventory &inventory,
    const std::wstring &keyPath,
    std::unique_ptr<ext::RandomAccessSource> *game, std::wstring *error) {
    using namespace detail;
    game->reset();
    for (const image::Partition &candidate : inventory.partitions) {
        if (candidate.fileSystem != image::FileSystem::Luks2) continue;
        auto decrypted = card::open(imagePath, offset(candidate), bytes(candidate), keyPath, error);
        if (!decrypted) return false;
        std::vector<std::string> roots;
        if (!ext::rootEntries(*decrypted, &roots, nullptr)) continue;
        for (const std::string &root : roots)
            if (ext::pathExists(*decrypted, "/" + root + "/game", false,
                                nullptr)) {
                if (*game) {
                    setError(
                        error,
                        L"More than one partition contains a game executable.");
                    return false;
                }
                *game = std::move(decrypted);
                break;
            }
    }
    if (!*game) {
        setError(error,
                 L"No decrypted partition contains a game executable.");
        return false;
    }
    return true;
}

}  // namespace

bool readImageIdentity(const std::wstring &imagePath,
                       const std::wstring &keyPath,
                       ImageIdentity *identity, std::wstring *error) {
    using namespace detail;
    if (!identity) return false;
    *identity = {};
    image::Inventory inventory;
    if (!inspect(imagePath, &inventory, error)) return false;

    if (!card::readable(inventory.encrypted, error)) return false;
    LoadedIndex index;
    std::unique_ptr<ext::RandomAccessSource> decrypted;
    const image::Partition *gamePartition = nullptr;
    std::wstring plaintextError;
    ExtPartitionAccess access;
    if (findGamePartition(imagePath, inventory, &gamePartition,
                          &plaintextError)) {
        access.imagePath = &imagePath;
        access.offset = offset(*gamePartition);
        access.bytes = bytes(*gamePartition);
    } else if (keyPath.empty()) {
        setError(error, plaintextError);
        return false;
    } else if (openDecryptedGamePartition(imagePath, inventory, keyPath,
                                          &decrypted, error)) {
        access.source = decrypted.get();
    } else {
        return false;
    }
    if (!loadIndexFrom(access, &index, error, /*headerOnly=*/true)) return false;

    std::string reason;
    const auto resolved = package::resolveSidxIdentity(index.name, index.header, &reason);
    if (!resolved.valid) {
        setError(error, wide(reason));
        return false;
    }
    identity->gameId = resolved.gameId;
    identity->version = resolved.version;
    identity->versionSlug = resolved.versionSlug;
    return true;
}

bool list(const std::wstring &imagePath, unsigned number,
          const std::string &guestPath, bool recursive,
          std::wstring *output, std::wstring *error) {
    using namespace detail;
    if (!output) return false;
    image::Inventory inventory;
    if (!inspect(imagePath, &inventory, error)) return false;
    const image::Partition *selected = partition(inventory, number);
    if (!selected) {
        setError(error, L"No such partition: " + std::to_wstring(number));
        return false;
    }
    output->clear();
    if (selected->fileSystem == image::FileSystem::Fat) {
        if (guestPath != "/" && !guestPath.empty()) {
            setError(error,
                     L"Native FAT listing currently accepts only the root path.");
            return false;
        }
        std::vector<fat::RootEntry> entries;
        if (!fat::listRoot(imagePath, offset(*selected), bytes(*selected),
                           &entries, error))
            return false;
        for (const auto &entry : entries) {
            std::wostringstream line;
            line << (entry.directory ? L'd' : L'f') << L' '
                 << std::setw(12) << entry.size << L' ' << entry.name << L"\r\n";
            *output += line.str();
        }
        return true;
    }
    if (selected->fileSystem != image::FileSystem::Ext) {
        setError(error,
                 L"The selected partition is not a plaintext ext or FAT filesystem.");
        return false;
    }
    std::vector<ext::ListEntry> entries;
    if (!ext::list(imagePath, offset(*selected), bytes(*selected), guestPath,
                   recursive, &entries, error))
        return false;
    for (const auto &entry : entries) {
        std::wostringstream line;
        if (recursive) {
            line << static_cast<wchar_t>(entry.kind) << L' ' << std::setw(12)
                 << entry.size << L' ' << wide(entry.path);
        } else {
            line << static_cast<wchar_t>(entry.kind) << L' '
                 << std::setfill(L'0') << std::setw(4) << std::oct
                 << (entry.mode & 07777) << std::dec << std::setfill(L' ')
                 << L' ' << std::setw(12) << entry.size << L' '
                 << wide(entry.name);
            if (!entry.linkTarget.empty())
                line << L" -> " << wide(entry.linkTarget);
        }
        line << L"\r\n";
        *output += line.str();
    }
    return true;
}

}  // namespace kiki::native::imagetools
