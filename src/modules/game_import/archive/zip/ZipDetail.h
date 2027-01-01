#pragma once

#include "../../../../platform/ImportFile.h"

#include "Zip.h"
#include "DeflateIndex.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace kiki::native::zip::detail {

void setError(std::wstring *out, const std::wstring &message);
std::wstring nativePath(const std::wstring &path);
bool createDirectoryTree(const std::wstring &path, std::wstring *error);
bool removeTree(const std::wstring &path);
std::uint16_t u16(const std::uint8_t *bytes);
std::uint32_t u32(const std::uint8_t *bytes);
std::uint64_t u64(const std::uint8_t *bytes);

class Reader {
public:
    Reader() = default;
    explicit Reader(std::string_view memory);
    ~Reader() = default;
    bool open(const std::wstring &path, std::wstring *error);
    bool read(std::uint64_t offset, void *output, std::size_t bytes,
              std::wstring *error) const;
    std::uint64_t size() const;

private:
    io::File file_;
    const char *memory_ = nullptr;
    std::uint64_t size_ = 0;
};

struct Member {
    std::string name;
    std::uint16_t flags = 0;
    std::uint16_t method = 0;
    std::uint32_t crc = 0;
    std::uint64_t compressed = 0;
    std::uint64_t uncompressed = 0;
    std::uint64_t localOffset = 0;
    std::uint64_t centralOffset = 0;
    // High byte 3 (Unix) means external carries st_mode in its high 16 bits.
    std::uint16_t madeBy = 0;
    std::uint32_t external = 0;
};

bool importImageName(const std::string &name);
bool readMembers(const Reader &reader, std::vector<Member> *members,
                 std::wstring *error);
bool findImportMember(const Reader &reader, const std::string &requested,
                      Member *selected, std::wstring *error);

class CompressedInput {
public:
    CompressedInput(const Reader &reader, std::uint64_t offset,
                    std::uint64_t bytes);
    bool byte(std::uint8_t *value, std::wstring *error);
    std::uint64_t nextByte() const { return offset_ - (available_ - position_); }

private:
    const Reader &reader_;
    std::uint64_t offset_;
    std::uint64_t left_;
    std::array<std::uint8_t, 65536> buffer_{};
    std::size_t position_ = 0;
    std::size_t available_ = 0;
};

class Bits {
public:
    explicit Bits(CompressedInput &input);
    bool take(unsigned count, unsigned *value, std::wstring *error);
    void align();
    void save(DeflatePoint &point) const {
        point.input = input_.nextByte() - (bits_ ? 1 : 0);
        point.skipBits = bits_ ? 8 - bits_ : 0;
    }

private:
    CompressedInput &input_;
    std::uint64_t hold_ = 0;
    unsigned bits_ = 0;
};

using ByteSink = std::function<bool(const std::uint8_t *, std::size_t)>;

class Output {
public:
    enum class Check { SizeAndCrc, SizeOnly };
    explicit Output(Check check = Check::SizeAndCrc) : check_(check) {}
    ~Output() = default;
    bool open(const std::wstring &path, std::uint64_t maximum,
              std::wstring *error, const ImageProgress &progress = {},
              std::string member = {});
    void open(std::string *memory, std::uint64_t maximum);
    void open(const ByteSink &sink, std::uint64_t maximum);
    bool emit(std::uint8_t value, std::wstring *error);
    bool copy(unsigned distance, unsigned length, std::wstring *error);
    bool finish(std::uint64_t expected, std::uint32_t crc,
                std::wstring *error);
    std::uint64_t total() const { return total_; }
    void save(DeflatePoint &point) const {
        point.position = total_;
        if (std::any_of(window_.begin(), window_.end(), [](auto b) { return b != 0; }))
            point.history.assign(window_.begin(), window_.end());
    }
    void resume(const DeflatePoint &point) {
        total_ = point.position;
        std::copy(point.history.begin(), point.history.end(), window_.begin());
    }
    bool finishRange(std::wstring *error) { return flush(error); }
    void close();

private:
    static const std::array<std::uint32_t, 256> &crcTable();
    bool flush(std::wstring *error);
    io::File file_;
    std::string *memory_ = nullptr;
    ByteSink sink_;
    std::array<std::uint8_t, 32768> window_{};
    std::array<std::uint8_t, 65536> buffer_{};
    std::size_t used_ = 0;
    std::uint64_t total_ = 0;
    const Check check_;
    std::uint32_t crc_ = 0xffffffffU;
    std::uint64_t maximum_ = 0;
    ImageProgress progress_;
    std::string member_;
};

bool inflate(const Reader &reader, std::uint64_t offset,
             std::uint64_t bytes, Output *output, std::wstring *error,
             DeflateIndex *index = nullptr, const DeflatePoint *start = nullptr,
             std::uint64_t end = UINT64_MAX);
bool memberOffset(const Reader &reader, const Member &member,
                  std::uint64_t *offset, std::wstring *error);
bool safeMemberPath(const std::wstring &destination, const std::string &name,
                    std::wstring *path, bool *directory,
                    std::wstring *error);
bool streamMember(const Reader &reader, const Member &member,
                  const ByteSink &sink, std::wstring *error);
bool extractMember(const Reader &reader, const Member &member,
                   const std::wstring &outputPath, std::wstring *error);

}  // namespace kiki::native::zip::detail
