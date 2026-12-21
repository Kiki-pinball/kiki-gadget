#include "platform/ImportFile.h"
#include "RomSet.h"

#include <algorithm>
#include <array>
#include <set>
#include <string>
#include <vector>

namespace kiki::native::rom_set {
namespace {

constexpr std::uint32_t kZip32Limit = 0xffffffffU;
constexpr std::uint16_t kUtf8NameFlag = 0x0800;
constexpr std::uint16_t kUnixHost = 3;
constexpr std::uint16_t kZip64Field = 0x0001;
constexpr std::uint16_t kTimestampField = 0x5455;
constexpr std::uint32_t kDirectoryMode = 0040000;
constexpr std::uint32_t kRegularMode = 0100000;
constexpr std::uint32_t kSymlinkMode = 0120000;
constexpr std::uint32_t kPermissionBits = 07777;
// The runtime's archive index refuses longer member paths.
constexpr std::size_t kMaximumName = 4095;

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

const std::array<std::uint32_t, 256> &crcTable() {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> values{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int bit = 0; bit < 8; ++bit)
                c = (c & 1) ? 0xedb88320U ^ (c >> 1) : c >> 1;
            values[i] = c;
        }
        return values;
    }();
    return table;
}

std::uint32_t updateCrc(std::uint32_t crc, const std::uint8_t *data, std::size_t bytes) {
    const auto &table = crcTable();
    for (std::size_t i = 0; i < bytes; ++i)
        crc = table[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
    return crc;
}

// The runtime accepts relative '/'-separated names without NUL, backslashes,
// or empty, "." and ".." components.
bool validName(const std::string &name) {
    if (name.empty() || name.size() > kMaximumName || name.front() == '/') return false;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= name.size(); ++i) {
        const char c = i < name.size() ? name[i] : '/';
        if (c == '\0' || c == '\\') return false;
        if (c != '/') continue;
        const std::string_view part(name.data() + start, i - start);
        if (part.empty() || part == "." || part == "..") return false;
        start = i + 1;
    }
    return true;
}

// ZIP's DOS stamp has no zone; the runtime reads it as UTC, and the exact
// time also travels in the extended-timestamp field.
void dosStamp(std::uint32_t modified, std::uint16_t *time, std::uint16_t *date) {
    std::int64_t days = modified / 86400;
    const std::uint32_t second = modified % 86400;
    days += 719468;  // civil-from-days (H. Hinnant)
    const std::int64_t era = days / 146097;
    const unsigned dayOfEra = static_cast<unsigned>(days - era * 146097);
    const unsigned yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    const unsigned dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const unsigned shifted = (5 * dayOfYear + 2) / 153;
    const unsigned day = dayOfYear - (153 * shifted + 2) / 5 + 1;
    const unsigned month = shifted < 10 ? shifted + 3 : shifted - 9;
    const std::int64_t year = static_cast<std::int64_t>(yearOfEra) + era * 400 + (month <= 2);
    if (year < 1980 || year > 2107) {
        *time = 0;
        *date = (1 << 5) | 1;  // 1980-01-01, the earliest DOS date
        return;
    }
    *date = static_cast<std::uint16_t>(((year - 1980) << 9) | (month << 5) | day);
    *time = static_cast<std::uint16_t>(((second / 3600) << 11) | (((second / 60) % 60) << 5) | ((second % 60) / 2));
}

class ArchiveFile {
public:
    ~ArchiveFile() { close(); }
    bool create(const std::wstring &path, std::wstring *error) {
        if (!file_.create(path)) {
            setError(error, L"Cannot create " + path + L": " + io::lastError());
            return false;
        }
        return true;
    }
    std::uint64_t offset() const { return offset_ + buffer_.size(); }
    bool write(const void *data, std::size_t bytes, std::wstring *error) {
        const auto *begin = static_cast<const std::uint8_t *>(data);
        buffer_.insert(buffer_.end(), begin, begin + bytes);
        return buffer_.size() < kFlushBytes || flush(error);
    }
    bool u16(std::uint16_t value, std::wstring *error) {
        const std::uint8_t bytes[2] = {static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8)};
        return write(bytes, sizeof(bytes), error);
    }
    bool u32(std::uint32_t value, std::wstring *error) {
        return u16(static_cast<std::uint16_t>(value), error) &&
               u16(static_cast<std::uint16_t>(value >> 16), error);
    }
    bool u64(std::uint64_t value, std::wstring *error) {
        return u32(static_cast<std::uint32_t>(value), error) &&
               u32(static_cast<std::uint32_t>(value >> 32), error);
    }
    // Rewrites four bytes already written, then continues at the end.
    bool patch32(std::uint64_t at, std::uint32_t value, std::wstring *error) {
        if (at >= offset_) {
            // Still buffered: patch in memory.
            for (int i = 0; i < 4; ++i)
                buffer_[static_cast<std::size_t>(at - offset_) + i] = static_cast<std::uint8_t>(value >> (8 * i));
            return true;
        }
        // Straddling a flush boundary: put everything on disk first.
        if (at + 4 > offset_ && !flush(error)) return false;
        const std::uint8_t bytes[4] = {static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8),
                                       static_cast<std::uint8_t>(value >> 16), static_cast<std::uint8_t>(value >> 24)};
        if (!file_.seek(at) || !file_.write(bytes, sizeof(bytes)) || !file_.seek(offset_)) {
            setError(error, L"Cannot update the ROM set: " + io::lastError());
            return false;
        }
        return true;
    }
    bool finish(std::wstring *error) {
        if (!flush(error)) return false;
        if (!file_.flush()) {
            setError(error, L"Cannot finish the ROM set: " + io::lastError());
            return false;
        }
        close();
        return true;
    }
    void close() { file_.close(); }

private:
    static constexpr std::size_t kFlushBytes = 4 * 1024 * 1024;
    bool flush(std::wstring *error) {
        if (!file_.write(buffer_.data(), buffer_.size())) {
            setError(error, L"Cannot write the ROM set: " + io::lastError());
            return false;
        }
        offset_ += buffer_.size();
        buffer_.clear();
        return true;
    }
    io::File file_;
    std::uint64_t offset_ = 0;
    std::vector<std::uint8_t> buffer_;
};

struct Member {
    std::string name;  // '/'-terminated for a directory
    std::uint32_t mode = 0;
    std::uint32_t modified = 0;
    std::uint64_t bytes = 0;
    std::uint32_t crc = 0;
    std::uint64_t localOffset = 0;
};

bool zip64Size(const Member &member) { return member.bytes >= kZip32Limit; }

bool writeTimestamp(ArchiveFile *out, std::uint32_t modified, std::wstring *error) {
    const std::uint8_t flags = 1;  // modification time only
    return out->u16(kTimestampField, error) && out->u16(5, error) &&
           out->write(&flags, 1, error) && out->u32(modified, error);
}

bool writeLocalHeader(ArchiveFile *out, Member *member, std::wstring *error) {
    member->localOffset = out->offset();
    const bool zip64 = zip64Size(*member);
    const std::uint32_t size32 = zip64 ? kZip32Limit : static_cast<std::uint32_t>(member->bytes);
    std::uint16_t time = 0, date = 0;
    dosStamp(member->modified, &time, &date);
    return out->u32(0x04034b50, error) && out->u16(zip64 ? 45 : 20, error) &&
           out->u16(kUtf8NameFlag, error) && out->u16(0, error) && out->u16(time, error) &&
           out->u16(date, error) && out->u32(member->crc, error) && out->u32(size32, error) &&
           out->u32(size32, error) && out->u16(static_cast<std::uint16_t>(member->name.size()), error) &&
           out->u16(static_cast<std::uint16_t>((zip64 ? 20 : 0) + 9), error) &&
           out->write(member->name.data(), member->name.size(), error) &&
           (!zip64 || (out->u16(kZip64Field, error) && out->u16(16, error) &&
                       out->u64(member->bytes, error) && out->u64(member->bytes, error))) &&
           writeTimestamp(out, member->modified, error);
}

bool writeCentralHeader(ArchiveFile *out, const Member &member, std::wstring *error) {
    const bool size64 = zip64Size(member);
    const bool offset64 = member.localOffset >= kZip32Limit;
    const std::uint16_t zip64Bytes = static_cast<std::uint16_t>(
        (size64 || offset64) ? 4 + (size64 ? 16 : 0) + (offset64 ? 8 : 0) : 0);
    const std::uint32_t size32 = size64 ? kZip32Limit : static_cast<std::uint32_t>(member.bytes);
    const std::uint16_t version = (size64 || offset64) ? 45 : 20;
    std::uint16_t time = 0, date = 0;
    dosStamp(member.modified, &time, &date);
    const bool directory = (member.mode & 0170000) == kDirectoryMode;
    if (!out->u32(0x02014b50, error) || !out->u16(static_cast<std::uint16_t>((kUnixHost << 8) | version), error) ||
        !out->u16(version, error) || !out->u16(kUtf8NameFlag, error) || !out->u16(0, error) ||
        !out->u16(time, error) || !out->u16(date, error) || !out->u32(member.crc, error) ||
        !out->u32(size32, error) || !out->u32(size32, error) ||
        !out->u16(static_cast<std::uint16_t>(member.name.size()), error) ||
        !out->u16(static_cast<std::uint16_t>(zip64Bytes + 9), error) || !out->u16(0, error) ||
        !out->u16(0, error) || !out->u16(0, error) ||
        !out->u32((member.mode << 16) | (directory ? 0x10U : 0), error) ||
        !out->u32(offset64 ? kZip32Limit : static_cast<std::uint32_t>(member.localOffset), error) ||
        !out->write(member.name.data(), member.name.size(), error))
        return false;
    if (zip64Bytes) {
        if (!out->u16(kZip64Field, error) || !out->u16(static_cast<std::uint16_t>(zip64Bytes - 4), error) ||
            (size64 && (!out->u64(member.bytes, error) || !out->u64(member.bytes, error))) ||
            (offset64 && !out->u64(member.localOffset, error)))
            return false;
    }
    return writeTimestamp(out, member.modified, error);
}

bool writeEnd(ArchiveFile *out, std::uint64_t count, std::uint64_t centralOffset,
              std::uint64_t centralBytes, std::wstring *error) {
    const bool zip64 = count >= 0xffff || centralOffset >= kZip32Limit || centralBytes >= kZip32Limit;
    if (zip64) {
        const std::uint64_t recordOffset = out->offset();
        if (!out->u32(0x06064b50, error) || !out->u64(44, error) || !out->u16(45, error) ||
            !out->u16(45, error) || !out->u32(0, error) || !out->u32(0, error) ||
            !out->u64(count, error) || !out->u64(count, error) || !out->u64(centralBytes, error) ||
            !out->u64(centralOffset, error) || !out->u32(0x07064b50, error) ||
            !out->u32(0, error) || !out->u64(recordOffset, error) || !out->u32(1, error))
            return false;
    }
    return out->u32(0x06054b50, error) && out->u16(0, error) && out->u16(0, error) &&
           out->u16(zip64 ? 0xffff : static_cast<std::uint16_t>(count), error) &&
           out->u16(zip64 ? 0xffff : static_cast<std::uint16_t>(count), error) &&
           out->u32(zip64 ? kZip32Limit : static_cast<std::uint32_t>(centralBytes), error) &&
           out->u32(zip64 ? kZip32Limit : static_cast<std::uint32_t>(centralOffset), error) &&
           out->u16(0, error);
}

}  // namespace

struct Writer::State {
    ArchiveFile out;
    std::wstring output;
    std::wstring partial;
    std::vector<Member> members;
    std::set<std::string> names;
    bool open = false;
    bool failed = false;
    bool finished = false;

    // Validates and reserves a name; a failure leaves the set unusable.
    bool admit(const std::string &name, std::wstring *error) {
        if (!open || failed || finished) {
            setError(error, L"The ROM set is not open for writing.");
            return false;
        }
        if (!validName(name)) {
            setError(error, L"A ROM set cannot hold the path " + wide(name) + L".");
            failed = true;
            return false;
        }
        if (!names.insert(name).second) {
            setError(error, L"The ROM set already holds " + wide(name) + L".");
            failed = true;
            return false;
        }
        return true;
    }
};

Writer::Writer() : state_(std::make_unique<State>()) {}

Writer::~Writer() {
    if (state_->open && !state_->finished) {
        state_->out.close();
        io::removeFile(state_->partial);
    }
}

bool Writer::create(const std::wstring &output, std::wstring *error) {
    if (state_->open) {
        setError(error, L"The ROM set writer is already in use.");
        return false;
    }
    std::error_code ec;
    if (std::filesystem::exists(io::path(output), ec) || ec) {
        setError(error, L"The ROM set already exists: " + output);
        return false;
    }
    state_->output = output;
    state_->partial = output + L".kiki-partial";
    // A partial set left by an interrupted install is ours to replace.
    io::removeFile(state_->partial);
    if (!state_->out.create(state_->partial, error)) return false;
    state_->open = true;
    return true;
}

bool Writer::addDirectory(const std::string &name, std::uint32_t mode, std::uint32_t modified,
                          std::wstring *error) {
    if (!state_->admit(name, error)) return false;
    Member member;
    member.name = name + "/";
    member.mode = kDirectoryMode | (mode & kPermissionBits);
    member.modified = modified;
    if (!writeLocalHeader(&state_->out, &member, error)) {
        state_->failed = true;
        return false;
    }
    state_->members.push_back(std::move(member));
    return true;
}

bool Writer::addSymlink(const std::string &name, const std::string &target, std::uint32_t mode,
                        std::uint32_t modified, std::wstring *error) {
    if (!state_->admit(name, error)) return false;
    if (target.empty() || target.find('\0') != std::string::npos) {
        setError(error, L"The link " + wide(name) + L" has no usable target.");
        state_->failed = true;
        return false;
    }
    Member member;
    member.name = name;
    member.mode = kSymlinkMode | (mode & kPermissionBits);
    member.modified = modified;
    member.bytes = target.size();
    member.crc = updateCrc(0xffffffffU, reinterpret_cast<const std::uint8_t *>(target.data()), target.size()) ^
                 0xffffffffU;
    if (!writeLocalHeader(&state_->out, &member, error) ||
        !state_->out.write(target.data(), target.size(), error)) {
        state_->failed = true;
        return false;
    }
    state_->members.push_back(std::move(member));
    return true;
}

bool Writer::addFile(const std::string &name, std::uint64_t bytes, std::uint32_t mode,
                     std::uint32_t modified, const ByteSource &content, std::wstring *error) {
    if (!state_->admit(name, error)) return false;
    Member member;
    member.name = name;
    member.mode = kRegularMode | (mode & kPermissionBits);
    member.modified = modified;
    member.bytes = bytes;
    state_->failed = true;  // until the member is complete
    if (!writeLocalHeader(&state_->out, &member, error)) return false;
    std::uint32_t crc = 0xffffffffU;
    std::uint64_t written = 0;
    std::wstring writeError;
    const bool delivered = content(
        [&](const std::uint8_t *data, std::size_t size) {
            if (size > bytes - written) {
                writeError = wide(name) + L" is longer than its listed size.";
                return false;
            }
            crc = updateCrc(crc, data, size);
            written += size;
            return state_->out.write(data, size, &writeError);
        },
        error);
    if (!writeError.empty()) {
        setError(error, writeError);
        return false;
    }
    if (!delivered) {
        if (error && error->empty()) *error = L"Reading " + wide(name) + L" for the ROM set stopped.";
        return false;
    }
    if (written != bytes) {
        setError(error, wide(name) + L" is shorter than its listed size.");
        return false;
    }
    member.crc = crc ^ 0xffffffffU;
    if (!state_->out.patch32(member.localOffset + 14, member.crc, error)) return false;
    state_->members.push_back(std::move(member));
    state_->failed = false;
    return true;
}

bool Writer::hasMember(const std::string &name) const {
    return state_->names.count(name) != 0;
}

bool Writer::finish(std::wstring *error) {
    if (!state_->open || state_->failed || state_->finished) {
        setError(error, L"The ROM set is not open for writing.");
        return false;
    }
    State &state = *state_;
    const std::uint64_t centralOffset = state.out.offset();
    for (const Member &member : state.members)
        if (!writeCentralHeader(&state.out, member, error)) {
            state.failed = true;
            return false;
        }
    if (!writeEnd(&state.out, state.members.size(), centralOffset, state.out.offset() - centralOffset, error) ||
        !state.out.finish(error)) {
        state.failed = true;
        return false;
    }
    if (!io::publishNew(io::path(state.partial), io::path(state.output))) {
        setError(error, L"Cannot name the ROM set " + state.output + L": " + io::lastError());
        state.failed = true;
        return false;
    }
    state.finished = true;
    return true;
}

}  // namespace kiki::native::rom_set
