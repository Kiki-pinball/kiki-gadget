#include "ExtDetail.h"

#include <algorithm>

namespace kiki::native::ext::detail {

bool FileSystem::directory(std::uint32_t number,
                           std::vector<DirEntry> *entries,
                           std::wstring *error) const {
    std::vector<std::uint8_t> bytes;
    if (!readFile(number, &bytes, error)) return false;
    entries->clear();
    std::size_t position = 0;
    while (position + 8 <= bytes.size()) {
        const std::uint32_t child = u32(bytes.data() + position);
        const std::uint16_t record = u16(bytes.data() + position + 4);
        const std::uint8_t nameLength = bytes[position + 6];
        const std::uint8_t type = bytes[position + 7];
        if (record < 8 || record % 4 || position + record > bytes.size() ||
            nameLength > record - 8) {
            setError(error, L"An ext directory record is malformed.");
            return false;
        }
        if (child && nameLength) {
            std::string name(reinterpret_cast<const char *>(
                                 bytes.data() + position + 8),
                             nameLength);
            if (name != "." && name != "..")
                entries->push_back({std::move(name), child, type});
        }
        position += record;
    }
    std::sort(entries->begin(), entries->end(),
              [](const DirEntry &left, const DirEntry &right) {
                  return left.name < right.name;
              });
    return true;
}

bool FileSystem::resolve(std::string_view guestPath, std::uint32_t *number,
                         std::wstring *error) const {
    std::uint32_t current = 2;
    std::size_t position = 0;
    while (position < guestPath.size()) {
        while (position < guestPath.size() && guestPath[position] == '/')
            ++position;
        if (position == guestPath.size()) break;
        const std::size_t end = guestPath.find('/', position);
        const std::string_view part = guestPath.substr(
            position, end == std::string_view::npos
                          ? std::string_view::npos : end - position);
        if (part.empty() || part == "." || part == "..") return false;
        std::vector<DirEntry> entries;
        if (!directory(current, &entries, error)) return false;
        const auto found = std::find_if(
            entries.begin(), entries.end(), [&](const DirEntry &entry) {
                return entry.name == part;
            });
        if (found == entries.end()) return false;
        current = found->inode;
        position = end == std::string_view::npos ? guestPath.size() : end;
    }
    *number = current;
    return true;
}

namespace {

bool listDirectory(const FileSystem &fileSystem, std::uint32_t inode,
                   const std::string &base, bool recursive,
                   std::vector<ListEntry> *output,
                   std::set<std::uint32_t> *ancestors, unsigned depth,
                   std::wstring *error) {
    if (depth > 256 || !ancestors->insert(inode).second) {
        setError(error, L"The ext directory graph cycles or is too deep.");
        return false;
    }
    std::vector<DirEntry> entries;
    if (!fileSystem.directory(inode, &entries, error)) return false;
    for (const DirEntry &entry : entries) {
        std::uint16_t mode = 0;
        std::uint64_t size = 0;
        std::uint32_t modified = 0;
        if (!fileSystem.stat(entry.inode, &mode, &size, error, &modified))
            return false;
        const std::uint16_t type = mode & 0xf000;
        const char kind = type == 0x4000 ? 'd' :
                          type == 0x8000 ? 'f' :
                          type == 0xa000 ? 'l' : '?';
        const std::string path = base.empty() || base == "/"
            ? "/" + entry.name : base + "/" + entry.name;
        ListEntry listed{entry.name, path, kind, mode, size, {}, entry.inode,
                         modified};
        if (kind == 'l') {
            std::vector<std::uint8_t> link;
            if (!fileSystem.readLink(entry.inode, &link, error)) return false;
            listed.linkTarget.assign(link.begin(), link.end());
        }
        output->push_back(std::move(listed));
        if (recursive && kind == 'd' &&
            !listDirectory(fileSystem, entry.inode, path, true, output,
                           ancestors, depth + 1, error))
            return false;
    }
    ancestors->erase(inode);
    return true;
}

}  // namespace

bool listOpened(FileSystem *fileSystem, std::string_view guestPath,
                bool recursive, std::vector<ListEntry> *entries,
                std::wstring *error) {
    if (!entries) return false;
    std::uint32_t inode = 0;
    if (!fileSystem->resolve(guestPath, &inode, error)) {
        if (error && error->empty()) *error = L"The ext path was not found.";
        return false;
    }
    std::uint16_t mode = 0;
    std::uint64_t size = 0;
    if (!fileSystem->stat(inode, &mode, &size, error) ||
        (mode & 0xf000) != 0x4000) {
        if (error && error->empty())
            *error = L"The ext path is not a directory.";
        return false;
    }
    std::string base(guestPath);
    while (base.size() > 1 && base.back() == '/') base.pop_back();
    if (base.empty()) base = "/";
    entries->clear();
    std::set<std::uint32_t> ancestors;
    return listDirectory(*fileSystem, inode, base, recursive, entries,
                         &ancestors, 0, error);
}

}  // namespace kiki::native::ext::detail
