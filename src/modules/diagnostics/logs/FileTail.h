#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace kiki::native::file_tail {

struct Update {
    bool changed = false;
    bool reset = false;
    bool missing = false;
    std::string appended;
    std::uint64_t fileSize = 0;
};

class Reader {
public:
    explicit Reader(std::size_t retainedBytes = 512 * 1024)
        : retainedBytes_(retainedBytes) {}

    Update poll(const std::wstring &path, std::wstring *error = nullptr);
    void reset();

private:
    std::size_t retainedBytes_;
    std::uint64_t offset_ = 0;
    std::uint32_t volumeSerial_ = 0;
    std::uint64_t fileIndex_ = 0;
    bool identityKnown_ = false;
};

}  // namespace kiki::native::file_tail
