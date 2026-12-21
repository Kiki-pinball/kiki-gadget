#include "platform/ImportFile.h"
#ifdef _WIN32
#include <bcrypt.h>
#endif

#include "RomSet.h"
#include "VpmuLibraries.h"

#include "../zip/ZipDetail.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string_view>
#include <system_error>
#include <vector>

namespace kiki::native::rom_set {
namespace {

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

std::uint32_t updateCrc(std::uint32_t crc, const void *data, std::size_t size) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> values{};
        for (std::uint32_t i = 0; i < values.size(); ++i) {
            auto value = i;
            for (int bit = 0; bit < 8; ++bit)
                value = (value >> 1) ^ ((value & 1) ? 0xedb88320U : 0);
            values[i] = value;
        }
        return values;
    }();
    const auto *bytes = static_cast<const std::uint8_t *>(data);
    for (std::size_t i = 0; i < size; ++i) crc = table[(crc ^ bytes[i]) & 255] ^ (crc >> 8);
    return crc;
}

bool validMemberName(std::string name) {
    if (!name.empty() && name.back() == '/') name.pop_back();
    if (name.empty() || name.front() == '/' || name.find('\\') != std::string::npos ||
        name.find('\0') != std::string::npos) return false;
    for (std::size_t start = 0; start < name.size();) {
        auto end = name.find('/', start);
        if (end == std::string::npos) end = name.size();
        const auto part = name.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        start = end + 1;
    }
    return name.back() != '/';
}

bool corruptMember(const std::string &name, std::wstring *error);

#ifdef _WIN32
class Sha256 {
public:
    ~Sha256() {
        if (hash_) BCryptDestroyHash(hash_);
        if (algorithm_) BCryptCloseAlgorithmProvider(algorithm_, 0);
    }
    bool open() {
        DWORD objectBytes = 0, returned = 0;
        if (BCryptOpenAlgorithmProvider(&algorithm_, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0 ||
            BCryptGetProperty(algorithm_, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectBytes),
                              sizeof(objectBytes), &returned, 0) < 0 || !objectBytes)
            return false;
        object_.resize(objectBytes);
        return BCryptCreateHash(algorithm_, &hash_, object_.data(), objectBytes, nullptr, 0, 0) >= 0;
    }
    bool add(const void *data, std::size_t bytes) {
        return BCryptHashData(hash_, static_cast<PUCHAR>(const_cast<void *>(data)),
                              static_cast<ULONG>(bytes), 0) >= 0;
    }
    bool finish(std::string *hex) {
        std::array<UCHAR, 32> digest{};
        if (BCryptFinishHash(hash_, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0) return false;
        hex->clear();
        char pair[3];
        for (const UCHAR byte : digest) {
            std::snprintf(pair, sizeof(pair), "%02x", byte);
            hex->append(pair);
        }
        return true;
    }

private:
    BCRYPT_ALG_HANDLE algorithm_ = nullptr;
    BCRYPT_HASH_HANDLE hash_ = nullptr;
    std::vector<UCHAR> object_;
};
#endif

constexpr std::uint32_t kTypeBits = 0170000;
constexpr std::uint32_t kSymlinkMode = 0120000;

bool isSymlink(const zip::detail::Member &member) {
    return (member.madeBy >> 8) == 3 && ((member.external >> 16) & kTypeBits) == kSymlinkMode;
}

bool corruptMember(const std::string &name, std::wstring *error) {
    setError(error, L"The installation file is damaged (CRC mismatch in " + wide(name) +
                    L"). Your existing saves have not been changed. Repair the installation "
                    L"from its matching Stern SD-card image and try again.");
    return false;
}

// Where a stored member's bytes start, from its local header.
bool dataOffset(const zip::detail::Reader &reader, const zip::detail::Member &member,
                std::uint64_t *offset, std::wstring *error) {
    std::array<std::uint8_t, 30> header{};
    if (!reader.read(member.localOffset, header.data(), header.size(), error)) return false;
    if (zip::detail::u32(header.data()) != 0x04034b50 || zip::detail::u16(header.data() + 8) != 0) {
        setError(error, L"The ROM set entry " + wide(member.name) + L" is damaged.");
        return false;
    }
    *offset = member.localOffset + header.size() + zip::detail::u16(header.data() + 26) +
              zip::detail::u16(header.data() + 28);
    if (*offset > reader.size() || member.uncompressed > reader.size() - *offset) {
        setError(error, L"The ROM set entry " + wide(member.name) + L" points outside the file.");
        return false;
    }
    return true;
}

bool storedMembers(const zip::detail::Reader &reader, std::vector<zip::detail::Member> *members,
                   std::wstring *error) {
    if (!zip::detail::readMembers(reader, members, error)) return false;
    std::map<std::string, bool> names;
    for (const auto &member : *members) {
        std::string name = member.name;
        const bool directory = !name.empty() && name.back() == '/';
        if (directory) name.pop_back();
        if (!validMemberName(member.name) || !names.emplace(name, directory).second) {
            setError(error, L"The ROM set contains an unsafe or duplicate member name.");
            return false;
        }
        if (member.method != 0 || member.compressed != member.uncompressed) {
            setError(error, L"The ROM set stores " + wide(member.name) +
                                L" compressed. Kiki reads a set in place, so every file must be stored.");
            return false;
        }
        if (member.flags & 0x0041) {
            setError(error, L"The ROM set is encrypted.");
            return false;
        }
    }
    for (const auto &[name, directory] : names) {
        for (auto slash = name.find('/'); slash != std::string::npos; slash = name.find('/', slash + 1)) {
            const auto parent = names.find(name.substr(0, slash));
            if (parent != names.end() && !parent->second) {
                setError(error, L"The ROM set contains a member below a file or link.");
                return false;
            }
        }
    }
    return true;
}

// Resolve at most 16 links, including directory components such as
// /lib -> usr/lib. Never resolve these paths on the host filesystem.
using MemberMap = std::map<std::string, const zip::detail::Member *>;

MemberMap indexMembers(const std::vector<zip::detail::Member> &members) {
    MemberMap byName;
    for (const auto &member : members) {
        std::string name = member.name;
        if (!name.empty() && name.back() == '/') name.pop_back();
        byName.emplace(std::move(name), &member);
    }
    return byName;
}

const zip::detail::Member *resolveRootPath(const zip::detail::Reader &reader, const MemberMap &byName,
                                           const std::string &name, std::wstring *error) {
    if (name.rfind("root/", 0) != 0 || !validMemberName(name)) {
        setError(error, L"Expected a file inside the ROM set root.");
        return nullptr;
    }
    std::string current = kRootDirectory;
    std::string remaining = name.substr(current.size() + 1);
    unsigned links = 0;
    while (!remaining.empty()) {
        const auto slash = remaining.find('/');
        const auto part = remaining.substr(0, slash);
        remaining.erase(0, slash == std::string::npos ? remaining.size() : slash + 1);
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            if (current != kRootDirectory) current.resize(current.rfind('/'));
            continue;
        }
        const auto next = current + "/" + part;
        const auto found = byName.find(next);
        if (found == byName.end() || !isSymlink(*found->second)) {
            current = next;  // ZIP directories need not have explicit entries.
            continue;
        }
        const auto *link = found->second;
        if (++links > 16 || !link->uncompressed || link->uncompressed > 4096) {
            setError(error, L"The ROM set link " + wide(link->name) + L" is invalid or loops.");
            return nullptr;
        }
        std::uint64_t offset = 0;
        if (!dataOffset(reader, *link, &offset, error)) return nullptr;
        std::string target(static_cast<std::size_t>(link->uncompressed), ' ');
        if (!reader.read(offset, target.data(), target.size(), error)) return nullptr;
        if ((updateCrc(0xffffffffU, target.data(), target.size()) ^ 0xffffffffU) != link->crc ||
            target.find('\0') != std::string::npos) {
            corruptMember(link->name, error);
            return nullptr;
        }
        if (target.front() == '/') current = kRootDirectory;
        remaining = remaining.empty() ? target : target + "/" + remaining;
    }
    const auto result = byName.find(current);
    if (result != byName.end()) return result->second;
    setError(error, L"The ROM set has no file " + wide(name) + L".");
    return nullptr;
}

#ifdef _WIN32
bool copyMember(const zip::detail::Reader &reader, const zip::detail::Member &member,
                const std::filesystem::path &target, std::wstring *error) {
    std::uint64_t offset = 0;
    if (!dataOffset(reader, member, &offset, error)) return false;
    HANDLE file = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        setError(error, L"Cannot create " + target.wstring() + L".");
        return false;
    }
    std::vector<std::uint8_t> chunk(1024 * 1024);
    bool ok = true;
    std::uint32_t crc = 0xffffffffU;
    for (std::uint64_t done = 0; ok && done < member.uncompressed;) {
        const std::size_t bytes = static_cast<std::size_t>(
            std::min<std::uint64_t>(chunk.size(), member.uncompressed - done));
        DWORD wrote = 0;
        ok = reader.read(offset + done, chunk.data(), bytes, error) &&
             WriteFile(file, chunk.data(), static_cast<DWORD>(bytes), &wrote, nullptr) && wrote == bytes;
        if (ok) crc = updateCrc(crc, chunk.data(), bytes);
        done += bytes;
    }
    CloseHandle(file);
    if (ok && (crc ^ 0xffffffffU) != member.crc) ok = corruptMember(member.name, error);
    if (!ok) DeleteFileW(target.c_str());
    if (!ok && error && error->empty()) *error = L"Cannot write " + target.wstring() + L".";
    return ok;
}
#endif

}  // namespace

bool inspectRomSet(const std::wstring &path, SetInspection *inspection, std::wstring *error,
                   std::uint8_t *gameElfClass) {
    if (gameElfClass) *gameElfClass = 0;
    zip::detail::Reader reader;
    std::vector<zip::detail::Member> members;
    if (!reader.open(path, error) || !storedMembers(reader, &members, error)) return false;
    const zip::detail::Member *game = nullptr;
    std::size_t namespaces = 0;
    for (const char *name : kMutableNamespaces) {
        const std::string prefix = std::string(kRootDirectory) + "/" + name + "/";
        if (std::any_of(members.begin(), members.end(),
                        [&](const auto &member) { return member.name.rfind(prefix, 0) == 0; }))
            ++namespaces;
    }
    for (const auto &member : members)
        if (member.name == "game") game = &member;
    if (!game) {
        setError(error, L"The ZIP holds no game executable at its top level, so it is not a ROM set.");
        return false;
    }
    std::uint64_t gameOffset = 0;
    if (!dataOffset(reader, *game, &gameOffset, error)) return false;
    if (gameElfClass && !isSymlink(*game)) {
        std::array<std::uint8_t, 20> elf{};
        if (game->uncompressed >= elf.size() &&
            reader.read(gameOffset, elf.data(), elf.size(), error) &&
            (game->uncompressed != elf.size() ||
                (updateCrc(0xffffffffU, elf.data(), elf.size()) ^ 0xffffffffU) == game->crc) &&
            elf[0] == 0x7f && elf[1] == 'E' && elf[2] == 'L' && elf[3] == 'F' &&
            (elf[4] == 1 || elf[4] == 2))
            *gameElfClass = elf[4];
    }
    if (inspection) {
        inspection->members = members.size();
        inspection->gameOffset = gameOffset;
        inspection->gameBytes = game->uncompressed;
        inspection->selfContained = namespaces == std::size(kMutableNamespaces);
    }
    return true;
}

#ifdef _WIN32
// Match the gateway's versioned, padded envelope before accepting the ZIP.
// Never interpret or log the encrypted account information on the client.
static bool validReceipt(std::string_view data) {
    constexpr std::string_view prefix = R"({"schema":"kiki-romset/v1","iv":")";
    constexpr std::string_view middle = R"(","sealed":")";
    constexpr std::string_view alphabet = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_";
    if (data.size() != kReceiptBytes || data.back() != '\n' || data.substr(0, prefix.size()) != prefix)
        return false;
    data.remove_prefix(prefix.size());
    if (data.substr(0, 16).find_first_not_of(alphabet) != std::string_view::npos ||
        data.substr(16, middle.size()) != middle) return false;
    data.remove_prefix(16 + middle.size());
    const auto end = data.find_first_not_of(alphabet);
    return end != std::string_view::npos && end >= 24 && end % 4 != 1 &&
           data.substr(end, 2) == "\"}" &&
           data.substr(end + 2, data.size() - end - 3).find_first_not_of(' ') == std::string_view::npos;
}

bool memberSourceSha256(const std::wstring &path, std::string *hex, std::wstring *error,
                        const std::function<bool()> &cancelled) {
    using namespace zip::detail;
    Reader file;
    std::vector<Member> members;
    if (!hex || !file.open(path, error) || !readMembers(file, &members, error)) return false;
    const auto invalid = [&] {
        if (error) *error = L"The member ROM set is incomplete or has no valid download receipt.";
        return false;
    };
    if (members.size() < 2 || file.size() <= kMemberOverhead) return invalid();
    const auto &receipt = members.back();
    constexpr std::uint64_t nameBytes = sizeof(kReceiptName) - 1;
    constexpr std::uint64_t centralRecord = 46 + nameBytes + 12;
    const auto directory = members.front().centralOffset;
    const auto end = file.size() - 98;
    if (receipt.name != kReceiptName || receipt.method || receipt.flags || isSymlink(receipt) ||
        receipt.uncompressed != kReceiptBytes || receipt.compressed != kReceiptBytes ||
        receipt.localOffset >= directory || directory - receipt.localOffset != 30 + nameBytes + kReceiptBytes ||
        receipt.centralOffset < directory || receipt.centralOffset + centralRecord + 22 > end ||
        std::any_of(members.begin(), members.end() - 1, [&](const auto &m) {
            return m.name == kReceiptName || m.localOffset >= receipt.localOffset;
        })) return invalid();
    std::array<std::uint8_t, 98> trailer{};
    std::array<std::uint8_t, 46> central{};
    std::array<std::uint8_t, 30 + nameBytes> local{};
    std::string body(kReceiptBytes, '\0');
    if (!file.read(end, trailer.data(), trailer.size(), error) ||
        !file.read(receipt.centralOffset, central.data(), central.size(), error) ||
        !file.read(receipt.localOffset, local.data(), local.size(), error) ||
        !file.read(directory - kReceiptBytes, body.data(), body.size(), error)) return false;
    const auto footer = receipt.centralOffset + centralRecord;
    if (u32(trailer.data()) != 0x06064b50 || u64(trailer.data() + 48) != directory ||
        u64(trailer.data() + 40) != end - directory || u64(trailer.data() + 32) != members.size() ||
        u16(central.data() + 30) != 12 || u16(central.data() + 32) != end - footer ||
        u32(local.data()) != 0x04034b50 || u16(local.data() + 6) || u16(local.data() + 8) ||
        u16(local.data() + 26) != nameBytes || u16(local.data() + 28) ||
        !std::equal(local.begin() + 30, local.end(), kReceiptName) ||
        u32(local.data() + 14) != receipt.crc ||
        (updateCrc(0xffffffffU, body.data(), body.size()) ^ 0xffffffffU) != receipt.crc ||
        !validReceipt(body)) return invalid();

    // Hash the original local records, central directory and preserved footer
    // in order. Neither a pristine copy nor a personalized catalog hash exists.
    Sha256 hash;
    std::vector<std::uint8_t> chunk(1024 * 1024);
    const auto add = [&](std::uint64_t begin, std::uint64_t limit) {
        while (begin < limit) {
            if (cancelled && cancelled()) {
                if (error) *error = L"ROM set verification was cancelled.";
                return false;
            }
            const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(limit - begin, chunk.size()));
            if (!file.read(begin, chunk.data(), n, error) || !hash.add(chunk.data(), n)) return false;
            begin += n;
        }
        return true;
    };
    return hash.open() && add(0, receipt.localOffset) && add(directory, receipt.centralOffset) &&
           add(footer, end) && hash.finish(hex);
}

bool romSetGameSha256(const std::wstring &path, std::string *hex, std::wstring *error) {
    SetInspection inspection;
    if (!hex || !inspectRomSet(path, &inspection, error)) return false;
    zip::detail::Reader reader;
    Sha256 hash;
    if (!reader.open(path, error)) return false;
    if (!hash.open()) {
        setError(error, L"Windows could not initialize SHA-256.");
        return false;
    }
    std::vector<std::uint8_t> chunk(1024 * 1024);
    for (std::uint64_t done = 0; done < inspection.gameBytes;) {
        const std::size_t bytes = static_cast<std::size_t>(
            std::min<std::uint64_t>(chunk.size(), inspection.gameBytes - done));
        if (!reader.read(inspection.gameOffset + done, chunk.data(), bytes, error)) return false;
        if (!hash.add(chunk.data(), bytes)) {
            setError(error, L"Windows could not hash the game executable.");
            return false;
        }
        done += bytes;
    }
    if (!hash.finish(hex)) {
        setError(error, L"Windows could not finish the game hash.");
        return false;
    }
    return true;
}
#endif

bool verifyRomSet(const std::wstring &path, std::wstring *error,
                  const std::function<bool(std::uint64_t, std::uint64_t)> &progress) {
    zip::detail::Reader reader;
    std::vector<zip::detail::Member> members;
    if (!reader.open(path, error) || !storedMembers(reader, &members, error)) return false;
    std::uint64_t total = 0, done = 0;
    for (const auto &member : members) {
        if (member.uncompressed > UINT64_MAX - total) return false;
        total += member.uncompressed;
    }
    std::vector<std::uint8_t> chunk(1024 * 1024);
    for (const auto &member : members) {
        std::uint64_t offset = 0;
        if (!dataOffset(reader, member, &offset, error)) return false;
        std::uint32_t crc = 0xffffffffU;
        for (std::uint64_t at = 0; at < member.uncompressed;) {
            if (progress && !progress(done, total)) {
                setError(error, L"ROM set verification was cancelled.");
                return false;
            }
            const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(chunk.size(), member.uncompressed - at));
            if (!reader.read(offset + at, chunk.data(), count, error)) return false;
            crc = updateCrc(crc, chunk.data(), count);
            at += count;
            done += count;
        }
        if ((crc ^ 0xffffffffU) != member.crc) return corruptMember(member.name, error);
    }
    return !progress || progress(done, total);
}

bool listRomSet(const std::wstring &path, std::vector<MemberInfo> *members, std::wstring *error) {
    zip::detail::Reader reader;
    std::vector<zip::detail::Member> found;
    if (!members || !reader.open(path, error) || !storedMembers(reader, &found, error)) return false;
    members->clear();
    for (const auto &member : found)
        members->push_back({member.name, member.uncompressed, isSymlink(member), member.crc});
    return true;
}

std::wstring systemPath(const std::wstring &image) {
    const auto system = image + vpmuSuffix;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(io::path(system), ec))) return image;
    SetInspection source, projection;
    if (!inspectRomSet(image, &source, nullptr) || source.selfContained ||
        !inspectRomSet(system, &projection, nullptr) || !projection.selfContained) return image;
    std::vector<MemberInfo> original, projected;
    if (!listRomSet(image, &original, nullptr) || !listRomSet(system, &projected, nullptr)) return image;
    for (const auto &lib : vpmuLibraries) {
        const auto path = std::string("root/usr/lib/") + lib.name;
        if (std::none_of(projected.begin(), projected.end(), [&](const auto &item) {
                return item.name == path && item.bytes && !item.symlink;
            })) return image;
    }
    const auto matches = [&](const char *from, const char *to) {
        const auto a = std::find_if(original.begin(), original.end(), [&](const auto &m) { return m.name == from; });
        const auto b = std::find_if(projected.begin(), projected.end(), [&](const auto &m) { return m.name == to; });
        return a != original.end() && b != projected.end() && !a->symlink && !b->symlink &&
               a->bytes && a->bytes == b->bytes && a->crc == b->crc;
    };
    return matches("game", "game") && matches("boot/zImage", "root/mnt/boot/zImage") &&
           matches("root/lib/ld-linux.so.3", "root/lib/ld-linux.so.3") &&
           matches("root/lib/libc.so.6", "root/lib/libc.so.6") ? system : image;
}

bool readRomSetMember(const std::wstring &path, const std::string &name, std::size_t maximumBytes,
                      std::vector<std::uint8_t> *bytes, std::uint64_t *memberBytes,
                      std::wstring *error, bool followRootLinks) {
    zip::detail::Reader reader;
    std::vector<zip::detail::Member> members;
    if (!bytes || !reader.open(path, error) || !storedMembers(reader, &members, error)) return false;
    const zip::detail::Member *member = nullptr;
    if (followRootLinks) {
        member = resolveRootPath(reader, indexMembers(members), name, error);
        if (!member) return false;
    } else {
        const auto found = std::find_if(members.begin(), members.end(),
                                        [&](const auto &candidate) { return candidate.name == name; });
        if (found != members.end()) member = &*found;
    }
    if (!member || isSymlink(*member) || member->name.back() == '/') {
        setError(error, L"The ROM set has no file " + wide(name) + L".");
        return false;
    }
    std::uint64_t offset = 0;
    if (!dataOffset(reader, *member, &offset, error)) return false;
    bytes->assign(static_cast<std::size_t>(std::min<std::uint64_t>(member->uncompressed, maximumBytes)), 0);
    if (memberBytes) *memberBytes = member->uncompressed;
    if (!bytes->empty() && !reader.read(offset, bytes->data(), bytes->size(), error)) return false;
    if (bytes->size() == member->uncompressed &&
        (updateCrc(0xffffffffU, bytes->data(), bytes->size()) ^ 0xffffffffU) != member->crc)
        return corruptMember(member->name, error);
    return true;
}

#ifdef _WIN32
bool copyRomSetDirectory(const std::wstring &path, const std::string &relative,
                         const std::wstring &destination, std::wstring *error) {
    namespace fs = std::filesystem;
    zip::detail::Reader reader;
    std::vector<zip::detail::Member> members;
    if (!reader.open(path, error) || !storedMembers(reader, &members, error)) return false;
    const auto byName = indexMembers(members);
    const std::string prefix = std::string(kRootDirectory) + "/" + relative + "/";
    std::vector<const zip::detail::Member *> below;
    for (const auto &member : members)
        if (member.name.rfind(prefix, 0) == 0) below.push_back(&member);
    if (below.empty()) {
        setError(error, L"The ROM set " + path + L" has no Stern root folder " + wide(prefix) +
                            L". Install the game again from its Stern image.");
        return false;
    }
    std::sort(below.begin(), below.end(),
              [](const auto *a, const auto *b) { return a->name < b->name; });
    // Check the entire Windows projection before creating state. Linux
    // filenames elsewhere in the virtual root retain their original spelling.
    std::map<std::string, fs::path> targets;
    for (const auto *member : below) {
        const std::string rest = member->name.substr(prefix.size());
        if (rest.empty()) continue;
        std::wstring target;
        bool directory = false;
        if (!zip::detail::safeMemberPath(destination, rest, &target, &directory, error)) return false;
        targets.emplace(member->name, target);
    }
    std::error_code ec;
    const fs::path root(destination);
    if (fs::exists(root, ec) || !fs::create_directories(root, ec)) {
        setError(error, L"Cannot create " + destination + L".");
        return false;
    }
    for (const zip::detail::Member *member : below) {
        const std::string rest = member->name.substr(prefix.size());
        if (rest.empty()) continue;
        const fs::path target = targets.at(member->name);
        if (rest.back() == '/') {
            fs::create_directories(target, ec);
            if (ec) {
                setError(error, L"Cannot create " + target.wstring() + L".");
                return false;
            }
            continue;
        }
        fs::create_directories(target.parent_path(), ec);
        const zip::detail::Member *source = member;
        if (isSymlink(*member)) {
            source = resolveRootPath(reader, byName, member->name, error);
            if (!source) return false;
            if (!source->name.empty() && source->name.back() == '/') {
                setError(error, L"Gadget cannot seed the ROM set link " + wide(member->name) +
                                    L", which names a folder.");
                return false;
            }
        }
        if (!copyMember(reader, *source, target, error)) return false;
    }
    return true;
}
#endif

}  // namespace kiki::native::rom_set
