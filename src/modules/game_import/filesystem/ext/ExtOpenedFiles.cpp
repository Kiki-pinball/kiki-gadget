#include "ExtDetail.h"

namespace kiki::native::ext::detail {

bool readOpened(FileSystem *fileSystem, std::string_view guestPath,
                std::vector<std::uint8_t> *bytes, std::wstring *error) {
    if (!bytes) return false;
    std::uint32_t inode = 0;
    std::uint16_t mode = 0;
    std::uint64_t size = 0;
    if (!fileSystem->resolve(guestPath, &inode, error) ||
        !fileSystem->stat(inode, &mode, &size, error) ||
        (mode & 0xf000) != 0x8000) {
        if (error && error->empty())
            *error = L"The ext path is not a regular file.";
        return false;
    }
    return fileSystem->readFile(inode, bytes, error);
}

bool readHeadOpened(FileSystem *fileSystem, std::string_view guestPath,
                    std::size_t maximum,
                    std::vector<std::uint8_t> *bytes, std::wstring *error) {
    if (!bytes) return false;
    std::uint32_t inode = 0;
    std::uint16_t mode = 0;
    std::uint64_t size = 0;
    if (!fileSystem->resolve(guestPath, &inode, error) ||
        !fileSystem->stat(inode, &mode, &size, error) ||
        (mode & 0xf000) != 0x8000) {
        if (error && error->empty())
            *error = L"The ext path is not a regular file.";
        return false;
    }
    return fileSystem->readFileHead(inode, maximum, bytes, error);
}

#ifdef _WIN32
bool streamOpened(FileSystem *fileSystem, std::string_view guestPath,
                  HANDLE output, std::uint64_t *bytes, std::wstring *error) {
    if (!bytes || !output || output == INVALID_HANDLE_VALUE) return false;
    std::uint32_t inode = 0;
    std::uint16_t mode = 0;
    std::uint64_t size = 0;
    if (!fileSystem->resolve(guestPath, &inode, error) ||
        !fileSystem->stat(inode, &mode, &size, error) ||
        (mode & 0xf000) != 0x8000) {
        if (error && error->empty())
            *error = L"The ext path is not a regular file.";
        return false;
    }
    return fileSystem->streamFile(inode, output, bytes, error);
}
#endif

}  // namespace kiki::native::ext::detail
