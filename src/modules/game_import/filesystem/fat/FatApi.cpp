#include "Fat.h"
#include "FatDetail.h"

#include <algorithm>

namespace kiki::native::fat {

bool hasRootFile(const image::CardSource &imagePath,
                 std::uint64_t partitionOffset,
                 std::uint64_t partitionBytes, std::wstring_view name,
                 std::wstring *error) {
    detail::FileSystem fileSystem;
    if (!fileSystem.open(imagePath, partitionOffset, partitionBytes, error))
        return false;
    std::vector<detail::Entry> entries;
    if (!fileSystem.directory(0, &entries, error)) return false;
    return std::any_of(entries.begin(), entries.end(),
                       [&](const detail::Entry &entry) {
        return !entry.directory &&
               io::equalCase(entry.name, name);
    });
}

bool listRoot(const image::CardSource &imagePath, std::uint64_t partitionOffset,
              std::uint64_t partitionBytes,
              std::vector<RootEntry> *entries, std::wstring *error) {
    if (!entries) return false;
    detail::FileSystem fileSystem;
    if (!fileSystem.open(imagePath, partitionOffset, partitionBytes, error))
        return false;
    std::vector<detail::Entry> internal;
    if (!fileSystem.directory(0, &internal, error)) return false;
    entries->clear();
    for (const detail::Entry &entry : internal)
        entries->push_back({entry.name, entry.size, entry.directory});
    if (error) error->clear();
    return true;
}

#ifdef _WIN32
bool streamRootFile(const image::CardSource &imagePath,
                    std::uint64_t partitionOffset,
                    std::uint64_t partitionBytes, std::wstring_view name,
                    void *outputHandle, std::uint64_t *bytes,
                    std::wstring *error) {
    if (!bytes || !outputHandle || outputHandle == INVALID_HANDLE_VALUE)
        return false;
    const HANDLE output = static_cast<HANDLE>(outputHandle);
    return streamRootFile(
        imagePath, partitionOffset, partitionBytes, name,
        [&](const std::uint8_t *data, std::size_t size) {
            DWORD written = 0;
            if (WriteFile(output, data, static_cast<DWORD>(size), &written,
                          nullptr) && written == size)
                return true;
            detail::setError(error, L"Cannot write an extracted FAT file: " +
                                        windowsError(GetLastError()));
            return false;
        },
        bytes, error);
}
#endif

bool streamRootFile(const image::CardSource &imagePath,
                    std::uint64_t partitionOffset,
                    std::uint64_t partitionBytes, std::wstring_view name,
                    const ByteSink &sink, std::uint64_t *bytes,
                    std::wstring *error) {
    if (!bytes || !sink) return false;
    detail::FileSystem fileSystem;
    if (!fileSystem.open(imagePath, partitionOffset, partitionBytes, error))
        return false;
    std::vector<detail::Entry> entries;
    if (!fileSystem.directory(0, &entries, error)) return false;
    const auto found = std::find_if(
        entries.begin(), entries.end(), [&](const detail::Entry &entry) {
            return !entry.directory &&
                   io::equalCase(entry.name, name);
        });
    if (found == entries.end()) {
        detail::setError(error, L"The FAT root file was not found.");
        return false;
    }
    if (!fileSystem.stream(*found, sink, error))
        return false;
    *bytes = found->size;
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::fat
