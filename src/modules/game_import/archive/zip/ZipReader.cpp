#include "ZipDetail.h"

#include <limits>
#include <cstring>

namespace kiki::native::zip::detail {

std::uint16_t u16(const std::uint8_t *bytes) {
    return static_cast<std::uint16_t>(bytes[0] | bytes[1] << 8);
}

std::uint32_t u32(const std::uint8_t *bytes) {
    return static_cast<std::uint32_t>(bytes[0]) |
           static_cast<std::uint32_t>(bytes[1]) << 8 |
           static_cast<std::uint32_t>(bytes[2]) << 16 |
           static_cast<std::uint32_t>(bytes[3]) << 24;
}

std::uint64_t u64(const std::uint8_t *bytes) {
    return static_cast<std::uint64_t>(u32(bytes)) |
           static_cast<std::uint64_t>(u32(bytes + 4)) << 32;
}

Reader::Reader(std::string_view memory)
    : memory_(memory.data()), size_(memory.size()) {}

bool Reader::open(const std::wstring &path, std::wstring *error) {
    if (!file_.open(nativePath(path))) {
        setError(error, L"Cannot open ZIP archive " + path + L": " + io::lastError());
        return false;
    }
    size_ = file_.size();
    return true;
}

bool Reader::read(std::uint64_t offset, void *output, std::size_t bytes,
                  std::wstring *error) const {
    if (offset > size_ || bytes > size_ - offset ||
        bytes > std::numeric_limits<std::uint32_t>::max()) {
        setError(error, L"A ZIP structure points outside the archive.");
        return false;
    }
    if (memory_) {
        if (bytes) std::memcpy(output, memory_ + offset, bytes);
        return true;
    }
    if (file_.read(offset, output, bytes)) return true;
    setError(error, L"Cannot read ZIP archive: " + io::lastError());
    return false;
}

std::uint64_t Reader::size() const {
    return size_;
}

}  // namespace kiki::native::zip::detail
