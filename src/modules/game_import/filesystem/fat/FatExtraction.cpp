#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "Fat.h"
#include "FatDetail.h"

#include "../../../../platform/windows/PortableEnvironment.h"

#include <set>

namespace kiki::native::fat {
namespace {

bool extractDirectory(const detail::FileSystem &fileSystem,
                      std::uint32_t cluster,
                      const std::wstring &destination, ExtractStats *stats,
                      std::set<std::uint32_t> *ancestors, unsigned depth,
                      std::wstring *error,
                      const ExtractProgress &progress) {
    if (depth > 128 || (cluster && !ancestors->insert(cluster).second)) {
        detail::setError(error,
                         L"The FAT directory graph cycles or is too deep.");
        return false;
    }
    std::vector<detail::Entry> entries;
    if (!fileSystem.directory(cluster, &entries, error)) return false;
    for (const detail::Entry &entry : entries) {
        const std::wstring target = joinPath(destination, entry.name);
        if (entry.directory) {
            if (!CreateDirectoryW(target.c_str(), nullptr)) {
                detail::setError(
                    error, L"Cannot create FAT extraction directory " +
                               displayPath(target));
                return false;
            }
            ++stats->directories;
            if (!extractDirectory(fileSystem, entry.cluster, target, stats,
                                  ancestors, depth + 1, error, progress))
                return false;
        } else {
            if (progress && !progress(target, *stats)) {
                detail::setError(error, L"File extraction was cancelled.");
                return false;
            }
            const std::wstring partial = target + L".kiki-partial";
            HANDLE output = CreateFileW(partial.c_str(), GENERIC_WRITE, 0,
                                        nullptr, CREATE_NEW,
                                        FILE_ATTRIBUTE_NORMAL, nullptr);
            if (output == INVALID_HANDLE_VALUE) {
                detail::setError(
                    error, L"Cannot create extracted FAT file " +
                               displayPath(target) + L": " +
                               windowsError(GetLastError()));
                return false;
            }
            const bool streamed = fileSystem.stream(entry, output, error);
            const bool flushed = streamed && FlushFileBuffers(output);
            const DWORD flushError = flushed ? ERROR_SUCCESS : GetLastError();
            CloseHandle(output);
            if (!streamed || !flushed) {
                DeleteFileW(partial.c_str());
                if (streamed)
                    detail::setError(
                        error, L"Cannot flush extracted FAT file " +
                                   displayPath(target) + L": " +
                                   windowsError(flushError));
                return false;
            }
            if (!MoveFileExW(partial.c_str(), target.c_str(),
                             MOVEFILE_WRITE_THROUGH)) {
                const DWORD moveError = GetLastError();
                DeleteFileW(partial.c_str());
                detail::setError(
                    error, L"Cannot publish extracted FAT file " +
                               displayPath(target) + L": " +
                               windowsError(moveError));
                return false;
            }
            ++stats->files;
            stats->bytes += entry.size;
            if (progress && !progress(target, *stats)) {
                detail::setError(error, L"File extraction was cancelled.");
                return false;
            }
        }
    }
    if (cluster) ancestors->erase(cluster);
    return true;
}

}  // namespace

bool extract(const std::wstring &imagePath, std::uint64_t partitionOffset,
             std::uint64_t partitionBytes, const std::wstring &destination,
             ExtractStats *stats, std::wstring *error,
             const ExtractProgress &progress) {
    if (!stats || destination.empty()) {
        detail::setError(
            error, L"The FAT extraction destination must not already exist.");
        return false;
    }
    // Extracted paths use the extended-length spelling so they work past
    // MAX_PATH even without Windows long-path support; callers keep seeing
    // ordinary paths in progress reports and messages.
    const std::wstring native = extendedLengthPath(destination);
    if (GetFileAttributesW(native.c_str()) != INVALID_FILE_ATTRIBUTES) {
        detail::setError(
            error, L"The FAT extraction destination must not already exist.");
        return false;
    }
    detail::FileSystem fileSystem;
    if (!fileSystem.open(imagePath, partitionOffset, partitionBytes, error))
        return false;
    if (!CreateDirectoryW(native.c_str(), nullptr)) {
        detail::setError(error,
                         L"Cannot create the FAT extraction destination.");
        return false;
    }
    const ExtractProgress reported = progress
        ? ExtractProgress([&progress](std::wstring_view path,
                                      const ExtractStats &current) {
              return progress(displayPath(std::wstring(path)), current);
          })
        : ExtractProgress{};
    *stats = {};
    stats->directories = 1;
    std::set<std::uint32_t> ancestors;
    if (!extractDirectory(fileSystem, 0, native, stats, &ancestors, 0, error,
                          reported))
        return false;
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::fat
