#include "ZipDetail.h"

#include <algorithm>

namespace kiki::native::zip::detail {

CompressedInput::CompressedInput(const Reader &reader, std::uint64_t offset,
                                 std::uint64_t bytes)
    : reader_(reader), offset_(offset), left_(bytes) {}

bool CompressedInput::byte(std::uint8_t *value, std::wstring *error) {
    if (position_ == available_) {
        if (!left_) {
            setError(error, L"The deflate stream ends unexpectedly.");
            return false;
        }
        available_ = static_cast<std::size_t>(
            std::min<std::uint64_t>(left_, buffer_.size()));
        if (!reader_.read(offset_, buffer_.data(), available_, error))
            return false;
        offset_ += available_;
        left_ -= available_;
        position_ = 0;
    }
    *value = buffer_[position_++];
    return true;
}

Bits::Bits(CompressedInput &input) : input_(input) {}

bool Bits::take(unsigned count, unsigned *value, std::wstring *error) {
    while (bits_ < count) {
        std::uint8_t byte = 0;
        if (!input_.byte(&byte, error)) return false;
        hold_ |= static_cast<std::uint64_t>(byte) << bits_;
        bits_ += 8;
    }
    *value = static_cast<unsigned>(hold_ & ((1ULL << count) - 1));
    hold_ >>= count;
    bits_ -= count;
    return true;
}

void Bits::align() {
    hold_ = 0;
    bits_ = 0;
}

bool Output::open(const std::wstring &path, std::uint64_t maximum,
                  std::wstring *error, const ImageProgress &progress,
                  std::string member) {
    if (file_.create(path)) {
        maximum_ = maximum;
        progress_ = progress;
        member_ = std::move(member);
        return true;
    }
    setError(error, L"Cannot create temporary raw image " + path + L": " +
                        io::lastError());
    return false;
}

void Output::open(std::string *memory, std::uint64_t maximum) {
    memory_ = memory;
    maximum_ = maximum;
}

void Output::open(const ByteSink &sink, std::uint64_t maximum) {
    sink_ = sink;
    maximum_ = maximum;
}

bool Output::emit(std::uint8_t value, std::wstring *error) {
    if (total_ >= maximum_) {
        setError(error, L"The deflate stream exceeds its declared ZIP size.");
        return false;
    }
    window_[total_ & 32767] = value;
    buffer_[used_++] = value;
    ++total_;
    return used_ < buffer_.size() || flush(error);
}

bool Output::copy(unsigned distance, unsigned length, std::wstring *error) {
    if (!distance || distance > 32768 || distance > total_) {
        setError(error, L"The deflate stream has an invalid back-reference.");
        return false;
    }
    while (length--) {
        const std::uint8_t value = window_[(total_ - distance) & 32767];
        if (!emit(value, error)) return false;
    }
    return true;
}

bool Output::finish(std::uint64_t expected, std::uint32_t crc,
                    std::wstring *error) {
    if (!flush(error)) return false;
    if (!sink_ && !memory_ && !file_.flush()) {
        setError(error, L"Cannot flush the temporary raw image: " +
                            io::lastError());
        return false;
    }
    if (total_ != expected) {
        setError(error, L"The expanded ZIP member does not match its declared size.");
        return false;
    }
    if (check_ == Check::SizeAndCrc && (crc_ ^ 0xffffffffU) != crc) {
        setError(error, L"The extracted raw image fails its ZIP size or CRC check (" +
                            std::to_wstring(total_) + L"/" +
                            std::to_wstring(expected) + L" bytes, CRC " +
                            std::to_wstring(crc_ ^ 0xffffffffU) + L"/" +
                            std::to_wstring(crc) + L").");
        return false;
    }
    close();
    return true;
}

void Output::close() {
    file_.close();
}

const std::array<std::uint32_t, 256> &Output::crcTable() {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> values{};
        for (unsigned index = 0; index < values.size(); ++index) {
            std::uint32_t value = index;
            for (unsigned bit = 0; bit < 8; ++bit)
                value = value & 1 ? 0xedb88320U ^ (value >> 1) : value >> 1;
            values[index] = value;
        }
        return values;
    }();
    return table;
}

bool Output::flush(std::wstring *error) {
    if (!used_) return true;
    if (check_ == Check::SizeAndCrc) {
        const auto &table = crcTable();
        for (size_t i = 0; i < used_; ++i)
            crc_ = table[(crc_ ^ buffer_[i]) & 0xff] ^ (crc_ >> 8);
    }
    if (sink_) {
        if (!sink_(buffer_.data(), used_)) {
            if (error && error->empty()) *error = L"ZIP member transfer was interrupted.";
            return false;
        }
        used_ = 0;
        return true;
    }
    if (memory_) {
        memory_->append(reinterpret_cast<const char *>(buffer_.data()), used_);
        used_ = 0;
        return true;
    }
    if (!file_.write(buffer_.data(), used_)) {
        setError(error, L"Cannot write the temporary raw image: " +
                            io::lastError());
        return false;
    }
    used_ = 0;
    if (progress_ && !progress_(total_, maximum_, member_)) {
        setError(error, L"ZIP image expansion was cancelled.");
        return false;
    }
    return true;
}

}  // namespace kiki::native::zip::detail
