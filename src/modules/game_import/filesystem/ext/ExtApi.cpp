#include "Ext.h"
#include "ExtDetail.h"

#include <set>

namespace kiki::native::ext {

bool inspect(const std::wstring &imagePath, std::uint64_t partitionOffset,
             std::uint64_t partitionBytes, Info *info, std::wstring *error) {
    if (!info) return false;
    detail::FileSystem fileSystem;
    if (!fileSystem.open(imagePath, partitionOffset, partitionBytes, error))
        return false;
    *info = fileSystem.info();
    if (error) error->clear();
    return true;
}

bool inspect(RandomAccessSource &source, Info *info, std::wstring *error) {
    if (!info) return false;
    detail::FileSystem fileSystem;
    if (!fileSystem.open(source, error)) return false;
    *info = fileSystem.info();
    if (error) error->clear();
    return true;
}

namespace {

bool pathExists(detail::FileSystem *fileSystem, std::string_view guestPath,
                bool directory, std::wstring *error) {
    std::uint32_t inode = 0;
    if (!fileSystem->resolve(guestPath, &inode, error)) return false;
    std::uint16_t mode = 0;
    std::uint64_t size = 0;
    if (!fileSystem->stat(inode, &mode, &size, error)) return false;
    if (error) error->clear();
    return directory ? (mode & 0xf000) == 0x4000
                     : (mode & 0xf000) == 0x8000;
}

bool rootEntries(detail::FileSystem *fileSystem,
                 std::vector<std::string> *names, std::wstring *error) {
    if (!names) return false;
    std::vector<detail::DirEntry> entries;
    if (!fileSystem->directory(2, &entries, error)) return false;
    names->clear();
    for (const detail::DirEntry &entry : entries) names->push_back(entry.name);
    return true;
}

}  // namespace

bool pathExists(const std::wstring &imagePath, std::uint64_t partitionOffset,
                std::uint64_t partitionBytes, std::string_view guestPath,
                bool directory, std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(imagePath, partitionOffset, partitionBytes, error) &&
           pathExists(&fileSystem, guestPath, directory, error);
}

bool pathExists(RandomAccessSource &source, std::string_view guestPath,
                bool directory, std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(source, error) &&
           pathExists(&fileSystem, guestPath, directory, error);
}

bool rootEntries(const std::wstring &imagePath,
                 std::uint64_t partitionOffset,
                 std::uint64_t partitionBytes,
                 std::vector<std::string> *names, std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(imagePath, partitionOffset, partitionBytes, error) &&
           rootEntries(&fileSystem, names, error);
}

bool rootEntries(RandomAccessSource &source,
                 std::vector<std::string> *names, std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(source, error) &&
           rootEntries(&fileSystem, names, error);
}

bool list(const std::wstring &imagePath, std::uint64_t partitionOffset,
          std::uint64_t partitionBytes, std::string_view guestPath,
          bool recursive, std::vector<ListEntry> *entries,
          std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(imagePath, partitionOffset, partitionBytes, error) &&
           detail::listOpened(&fileSystem, guestPath, recursive, entries, error);
}

bool list(RandomAccessSource &source, std::string_view guestPath,
          bool recursive, std::vector<ListEntry> *entries,
          std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(source, error) &&
           detail::listOpened(&fileSystem, guestPath, recursive, entries, error);
}

bool readFile(const std::wstring &imagePath, std::uint64_t partitionOffset,
              std::uint64_t partitionBytes, std::string_view guestPath,
              std::vector<std::uint8_t> *bytes, std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(imagePath, partitionOffset, partitionBytes, error) &&
           detail::readOpened(&fileSystem, guestPath, bytes, error);
}

bool readFile(RandomAccessSource &source, std::string_view guestPath,
              std::vector<std::uint8_t> *bytes, std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(source, error) &&
           detail::readOpened(&fileSystem, guestPath, bytes, error);
}

bool readFileHead(const std::wstring &imagePath,
                  std::uint64_t partitionOffset,
                  std::uint64_t partitionBytes,
                  std::string_view guestPath, std::size_t maximumBytes,
                  std::vector<std::uint8_t> *bytes, std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(imagePath, partitionOffset, partitionBytes, error) &&
           detail::readHeadOpened(&fileSystem, guestPath, maximumBytes, bytes,
                                  error);
}

#ifdef _WIN32
bool streamFile(const std::wstring &imagePath, std::uint64_t partitionOffset,
                std::uint64_t partitionBytes, std::string_view guestPath,
                void *outputHandle, std::uint64_t *bytes,
                std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(imagePath, partitionOffset, partitionBytes, error) &&
           detail::streamOpened(&fileSystem, guestPath,
                                static_cast<HANDLE>(outputHandle), bytes, error);
}

bool streamFile(RandomAccessSource &source, std::string_view guestPath,
                void *outputHandle, std::uint64_t *bytes,
                std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(source, error) &&
           detail::streamOpened(&fileSystem, guestPath,
                                static_cast<HANDLE>(outputHandle), bytes, error);
}

bool extractPath(const std::wstring &imagePath,
                 std::uint64_t partitionOffset,
                 std::uint64_t partitionBytes,
                 std::string_view guestPath,
                 const std::wstring &destination,
                 ExtractStats *stats, std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(imagePath, partitionOffset, partitionBytes, error) &&
           detail::extractOpened(&fileSystem, guestPath, destination, stats,
                                 error);
}

bool extractPath(RandomAccessSource &source, std::string_view guestPath,
                 const std::wstring &destination, ExtractStats *stats,
                 std::wstring *error) {
    detail::FileSystem fileSystem;
    return fileSystem.open(source, error) &&
           detail::extractOpened(&fileSystem, guestPath, destination, stats,
                                 error);
}

namespace {

bool extract(detail::FileSystem *fileSystem,
             const std::wstring &destination, ExtractStats *stats,
             std::wstring *error, const ExtractProgress &progress,
             bool requireCaseSensitivity) {
    if (!stats || destination.empty()) {
        detail::setError(
            error, L"The ext extraction destination must not already exist.");
        return false;
    }
    // Stern Linux trees run past MAX_PATH under an ordinary Tables folder,
    // so every path the extractor creates uses the extended-length spelling;
    // callers keep seeing ordinary paths in progress reports and messages.
    const std::wstring native = extendedLengthPath(destination);
    if (GetFileAttributesW(native.c_str()) != INVALID_FILE_ATTRIBUTES) {
        detail::setError(
            error, L"The ext extraction destination must not already exist.");
        return false;
    }
    const bool created = requireCaseSensitivity
        ? detail::createCaseSensitiveExtractionDestination(native, error)
        : CreateDirectoryW(native.c_str(), nullptr) != FALSE;
    if (!created) {
        if (!requireCaseSensitivity)
            detail::setError(error,
                             L"Cannot create the ext extraction destination: " +
                                 windowsError(GetLastError()));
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
    if (!detail::extractDirectory(*fileSystem, 2, native, stats, &ancestors,
                                  0, error, reported))
        return false;
    if (error) error->clear();
    return true;
}

}  // namespace

bool extract(const std::wstring &imagePath, std::uint64_t partitionOffset,
             std::uint64_t partitionBytes, const std::wstring &destination,
             ExtractStats *stats, std::wstring *error,
             const ExtractProgress &progress) {
    detail::FileSystem fileSystem;
    return fileSystem.open(imagePath, partitionOffset, partitionBytes, error) &&
           extract(&fileSystem, destination, stats, error, progress, true);
}

bool extract(RandomAccessSource &source, const std::wstring &destination,
             ExtractStats *stats, std::wstring *error,
             const ExtractProgress &progress) {
    detail::FileSystem fileSystem;
    return fileSystem.open(source, error) &&
           extract(&fileSystem, destination, stats, error, progress, true);
}

bool probeCaseSensitiveDestinationSupport(const std::wstring &parentDirectory,
                                          std::wstring *guidance) {
    const std::wstring probe = joinPath(
        parentDirectory,
        L".kiki-case-probe-" + std::to_wstring(GetCurrentProcessId()) +
            L"-" + std::to_wstring(GetTickCount64()));
    if (!detail::createCaseSensitiveExtractionDestination(probe, guidance))
        return false;
    if (guidance) guidance->clear();
    if (!RemoveDirectoryW(probe.c_str())) {
        // The empty probe directory resisted synchronous removal (for
        // example a scanner briefly holds it open); mark it for deletion
        // when the last handle closes so no probe is ever left behind.
        HANDLE cleanup = CreateFileW(
            probe.c_str(), DELETE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (cleanup != INVALID_HANDLE_VALUE) CloseHandle(cleanup);
    }
    return true;
}
#endif

Volume::Volume() = default;
Volume::~Volume() = default;

bool Volume::open(const std::wstring &imagePath, std::uint64_t partitionOffset,
                  std::uint64_t partitionBytes, std::wstring *error) {
    auto opened = std::make_unique<detail::FileSystem>();
    if (!opened->open(imagePath, partitionOffset, partitionBytes, error))
        return false;
    fileSystem_ = std::move(opened);
    return true;
}

bool Volume::open(RandomAccessSource &source, std::wstring *error) {
    auto opened = std::make_unique<detail::FileSystem>();
    if (!opened->open(source, error)) return false;
    fileSystem_ = std::move(opened);
    return true;
}

bool Volume::list(std::string_view guestPath, bool recursive,
                  std::vector<ListEntry> *entries, std::wstring *error) const {
    if (!fileSystem_) {
        detail::setError(error, L"The ext volume is not open.");
        return false;
    }
    return detail::listOpened(fileSystem_.get(), guestPath, recursive, entries,
                              error);
}

bool Volume::readHead(const ListEntry &file, std::size_t maximumBytes,
                      std::vector<std::uint8_t> *bytes,
                      std::wstring *error) const {
    if (!fileSystem_ || file.kind != 'f' || !bytes) {
        detail::setError(error, L"Only a listed regular file can be read.");
        return false;
    }
    return fileSystem_->readFileHead(file.inode, maximumBytes, bytes, error);
}

bool Volume::readAll(const ListEntry &file, std::vector<std::uint8_t> *bytes,
                     std::wstring *error) const {
    if (!fileSystem_ || file.kind != 'f' || !bytes) {
        detail::setError(error, L"Only a listed regular file can be read.");
        return false;
    }
    return fileSystem_->readFile(file.inode, bytes, error);
}

bool Volume::stream(const ListEntry &file, const ByteSink &sink,
                    std::wstring *error) const {
    if (!fileSystem_ || file.kind != 'f' || !sink) {
        detail::setError(error, L"Only a listed regular file can be streamed.");
        return false;
    }
    std::uint64_t streamed = 0;
    if (!fileSystem_->streamFile(file.inode, sink, &streamed, error))
        return false;
    if (streamed != file.size) {
        detail::setError(error, L"An ext file changed size while it was read.");
        return false;
    }
    return true;
}

}  // namespace kiki::native::ext
