#include "RawImageExtractionDetail.h"

#include "../filesystem/fat/Fat.h"

namespace kiki::native::extract::detail {

namespace {
class PartitionView final : public ext::RandomAccessSource {
public:
    PartitionView(const ext::RandomAccessSource &card, std::uint64_t offset, std::uint64_t bytes)
        : card_(card), offset_(offset), bytes_(bytes) {}
    std::uint64_t size() const override { return bytes_; }
    bool read(std::uint64_t at, void *out, size_t count, std::wstring *error) const override {
        if (at > bytes_ || count > bytes_ - at) {
            setError(error, L"Read outside the SD-card partition.");
            return false;
        }
        return card_.read(offset_ + at, out, count, error);
    }
private:
    const ext::RandomAccessSource &card_;
    std::uint64_t offset_, bytes_;
};
}

bool identifyPartitions(const image::CardSource &sourceImage,
                        const image::Inventory &inventory,
                        const std::wstring &keyPath,
                        PartitionSelection *selection,
                        std::wstring *error) {
    if (!selection) return false;
    *selection = {};
    if (!card::ready(inventory.encrypted, keyPath, error)) return false;
    std::wstring missingIndex;
    for (const image::Partition &partition : inventory.partitions) {
        if (!inventory.encrypted &&
            partition.fileSystem == image::FileSystem::Fat) {
            std::wstring fatError;
            const bool containsKernel = fat::hasRootFile(
                sourceImage, partition.firstLba * 512,
                partition.sectorCount * 512, L"zImage", &fatError);
            if (!fatError.empty()) {
                setError(error, fatError);
                return false;
            }
            if (containsKernel) {
                if (selection->boot) {
                    setError(error, L"More than one FAT partition contains zImage.");
                    return false;
                }
                selection->boot = &partition;
            }
        }
        if (partition.fileSystem != image::FileSystem::Ext &&
            partition.fileSystem != image::FileSystem::Luks2)
            continue;
        const std::uint64_t offset = partition.firstLba * 512;
        const std::uint64_t bytes = partition.sectorCount * 512;
        ext::RandomAccessSource *source = nullptr;
        if (partition.fileSystem == image::FileSystem::Luks2) {
            auto decrypted = card::open(sourceImage.path, offset, bytes, keyPath, error);
            if (!decrypted) return false;
            source = decrypted.get();
            selection->partitionSources.push_back(std::move(decrypted));
        } else if (sourceImage.stream) {
            auto view = std::make_unique<PartitionView>(*sourceImage.stream, offset, bytes);
            source = view.get();
            selection->partitionSources.push_back(std::move(view));
        }
        const bool isRoot = source
            ? ext::pathExists(*source, "/etc/init.d", true, nullptr)
            : ext::pathExists(sourceImage.path, offset, bytes, "/etc/init.d", true,
                              nullptr);
        if (!selection->root && isRoot) {
            selection->root = &partition;
            selection->rootSource = source;
        }
        std::vector<std::string> entries;
        const bool listed = source
            ? ext::rootEntries(*source, &entries, nullptr)
            : ext::rootEntries(sourceImage.path, offset, bytes, &entries, nullptr);
        if (!listed)
            continue;
        const bool hasPackageIndex = source
            ? ext::pathExists(*source, "/spk/index", true, nullptr)
            : ext::pathExists(sourceImage.path, offset, bytes, "/spk/index", true,
                              nullptr);
        for (const std::string &name : entries) {
            if (name == "lost+found" || name == "spk") continue;
            const std::string gamePath = "/" + name + "/game";
            const bool isGame = source
                ? ext::pathExists(*source, gamePath, false, nullptr)
                : ext::pathExists(sourceImage.path, offset, bytes, gamePath, false,
                                  nullptr);
            if (isGame && !hasPackageIndex)
                missingIndex = L"Found a game folder but no spk/index metadata. "
                               L"Cannot determine the version. Select the complete Stern SD image.";
            if (isGame && hasPackageIndex) {
                if (selection->game) {
                    setError(error, L"More than one ext partition contains a game executable.");
                    return false;
                }
                selection->game = &partition;
                selection->gameSource = source;
                selection->gameDirectory = name;
            }
        }
    }
    if (!selection->root || !selection->game) {
        if (!selection->game && !missingIndex.empty()) setError(error, missingIndex);
        else setError(error, !selection->game ?
            L"No game executable was found. Select a complete Stern SD image." :
            L"The game was found, but the system partition is missing. Select a complete Stern SD image.");
        return false;
    }
    return true;
}

}  // namespace kiki::native::extract::detail
