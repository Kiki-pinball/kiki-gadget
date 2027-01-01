#include "platform/ImportFile.h"
#ifdef _WIN32
#include <bcrypt.h>
#endif

#include "RomSet.h"

#include "../zip/ZipDetail.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <map>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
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

// Both keys and values borrow from the completed central directory.
using MemberMap = std::unordered_map<std::string_view, const zip::detail::Member *>;

bool storedMembers(const zip::detail::Reader &reader, std::vector<zip::detail::Member> *members,
                   std::wstring *error, MemberMap *index = nullptr) {
    if (!zip::detail::readMembers(reader, members, error)) return false;
    MemberMap names;
    names.reserve(members->size());
    for (const auto &member : *members) {
        std::string_view name = member.name;
        if (!name.empty() && name.back() == '/') name.remove_suffix(1);
        if (!validMemberName(member.name) || !names.emplace(name, &member).second) {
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
    for (const auto &entry : names) {
        const auto name = entry.first;
        for (auto slash = name.find('/'); slash != std::string::npos; slash = name.find('/', slash + 1)) {
            const auto parent = names.find(name.substr(0, slash));
            if (parent != names.end() && parent->second->name.back() != '/') {
                setError(error, L"The ROM set contains a member below a file or link.");
                return false;
            }
        }
    }
    if (index) *index = std::move(names);
    return true;
}

// Resolve at most 16 links, including directory components such as
// /lib -> usr/lib. Never resolve these paths on the host filesystem.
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
    std::array<bool, std::size(kMutableNamespaces)> namespaces{};
    if (inspection) *inspection = {};
    for (const auto &member : members) {
        if (member.name == "game") game = &member;
        if (!inspection || isSymlink(member)) continue;
        if (member.name.rfind("root/", 0) == 0) {
            const auto relative = std::string_view(member.name).substr(5);
            for (std::size_t i = 0; i < namespaces.size(); ++i) {
                const std::string_view dir = kMutableNamespaces[i];
                if (!namespaces[i] && relative.size() > dir.size() && relative[dir.size()] == '/' &&
                    relative.compare(0, dir.size(), dir) == 0) namespaces[i] = true;
            }
        }
        if (member.name == "boot/zImage" && member.uncompressed) inspection->kernel = true;
        if (member.name == kSpike2Loader && member.uncompressed) inspection->loader = true;
        constexpr std::string_view prefix = "root/games/spk/index/";
        if (member.name.rfind(prefix, 0) == 0) {
            const auto leaf = member.name.substr(prefix.size());
            if (leaf.size() > 5 && leaf.find('/') == std::string::npos &&
                io::equalCase(wide(leaf.substr(leaf.size() - 5)), L".sidx"))
                inspection->indexes.push_back(leaf);
        }
    }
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
            elf[0] == 0x7f && elf[1] == 'E' && elf[2] == 'L' && elf[3] == 'F' &&
            (elf[4] == 1 || elf[4] == 2) && elf[5] == 1) {
            *gameElfClass = elf[4];
            if (inspection) inspection->elfMachine = elf[18] | (unsigned(elf[19]) << 8);
        }
    }
    if (inspection) {
        inspection->members = members.size();
        inspection->gameOffset = gameOffset;
        inspection->gameBytes = game->uncompressed;
        inspection->selfContained = std::find(namespaces.begin(), namespaces.end(), false) == namespaces.end();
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

bool writeCompactSet(const std::wstring &source, const std::wstring &destination,
                     const Progress &progress, std::wstring *error) {
    zip::detail::Reader reader;
    std::vector<zip::detail::Member> members;
    MemberMap byName;
    if (!reader.open(source, error) || !storedMembers(reader, &members, error, &byName)) return false;
    // Check the two required boot files before streaming any game assets.
    const auto *loader = resolveRootPath(reader, byName, kSpike2Loader, error);
    if (!loader) return false;
    const auto boot = byName.find("boot/zImage");
    const auto *kernel = boot == byName.end()
        ? resolveRootPath(reader, byName, "root/mnt/boot/zImage", error) : boot->second;
    if (!kernel) return false;
    if (!loader->uncompressed || !kernel->uncompressed || isSymlink(*kernel)) {
        setError(error, L"The SPIKE 2 ZIP needs its kernel and loader.");
        return false;
    }
    Writer writer;
    if (!writer.create(destination, error)) return false;
    std::uint64_t total = 0, done = 0;
    const auto gameMember = [](const auto &name) {
        return name.rfind("root/", 0) != 0 && name.rfind("boot/", 0) != 0;
    };
    for (const auto &member : members)
        if (gameMember(member.name)) total += member.uncompressed;
    std::vector<std::uint8_t> buffer(1024 * 1024);
    const auto append = [&](const std::string &name, const zip::detail::Member &member) {
        const auto mode = member.external >> 16;
        if (name.back() == '/')
            return writer.addDirectory(name.substr(0, name.size() - 1), mode ? mode : 0755, 0, error);
        std::uint64_t offset = 0;
        if (!dataOffset(reader, member, &offset, error)) return false;
        if (isSymlink(member)) {
            if (!member.uncompressed || member.uncompressed > 4096) {
                setError(error, L"Cannot read the ROM link " + wide(name));
                return false;
            }
            std::string link(static_cast<std::size_t>(member.uncompressed), '\0');
            return reader.read(offset, link.data(), link.size(), error) &&
                writer.addSymlink(name, link, mode, 0, error);
        }
        return writer.addFile(name, member.uncompressed, mode ? mode : 0755, 0,
            [&](const ByteSink &sink, std::wstring *why) {
                for (std::uint64_t pos = 0; pos < member.uncompressed;) {
                    const auto chunk = static_cast<std::size_t>(
                        std::min<std::uint64_t>(member.uncompressed - pos, buffer.size()));
                    if (!reader.read(offset + pos, buffer.data(), chunk, why) ||
                        !sink(buffer.data(), chunk)) return false;
                    pos += chunk;
                    if (progress && gameMember(name) && !progress(done += chunk, total)) {
                        setError(why, L"ROM set installation was cancelled.");
                        return false;
                    }
                }
                return true;
            }, error);
    };
    for (const auto &m : members)
        if (gameMember(m.name) && !append(m.name, m)) return false;
    for (const auto *name : kSpike2RootFiles) {
        // Different board revisions can omit optional libraries.
        if (byName.find(name) == byName.end()) continue;
        const auto *member = std::string_view(name) == kSpike2Loader ? loader :
            resolveRootPath(reader, byName, name, error);
        if (!member || !append(name, *member)) return false;
    }
    if (!append("boot/zImage", *kernel)) return false;
    const auto receipt = byName.find(kReceiptName);
    if (receipt != byName.end() && !append(kReceiptName, *receipt->second)) return false;
    return writer.finish(error);
}

bool readRomSetMember(const std::wstring &path, const std::string &name, std::size_t maximumBytes,
                      std::vector<std::uint8_t> *bytes, std::uint64_t *memberBytes,
                      std::wstring *error, bool followRootLinks) {
    zip::detail::Reader reader;
    std::vector<zip::detail::Member> members;
    MemberMap byName;
    if (!bytes || !reader.open(path, error) || !storedMembers(reader, &members, error, &byName)) return false;
    const zip::detail::Member *member = nullptr;
    if (followRootLinks) {
        member = resolveRootPath(reader, byName, name, error);
        if (!member) return false;
    } else if (const auto found = byName.find(name); found != byName.end()) {
        member = found->second;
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
    MemberMap byName;
    if (!reader.open(path, error) || !storedMembers(reader, &members, error, &byName)) return false;
    const std::string prefix = std::string(kRootDirectory) + "/" + relative + "/";
    std::vector<const zip::detail::Member *> below;
    for (const auto &member : members)
        if (member.name.rfind(prefix, 0) == 0) below.push_back(&member);
    if (below.empty() && std::none_of(members.begin(), members.end(), [](const auto &m) {
            return m.name == "boot/zImage";
        })) {
        setError(error, L"The ROM set has no Stern root folder " + wide(prefix) + L".");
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
