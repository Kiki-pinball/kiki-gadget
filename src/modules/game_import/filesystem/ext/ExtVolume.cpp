#include "ExtDetail.h"

#include <array>
#include <limits>

namespace kiki::native::ext::detail {

std::uint16_t u16(const std::uint8_t *bytes) {
    return static_cast<std::uint16_t>(bytes[0] | bytes[1] << 8);
}

std::uint32_t u32(const std::uint8_t *bytes) {
    return static_cast<std::uint32_t>(bytes[0]) |
           static_cast<std::uint32_t>(bytes[1]) << 8 |
           static_cast<std::uint32_t>(bytes[2]) << 16 |
           static_cast<std::uint32_t>(bytes[3]) << 24;
}

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

bool FileSource::open(const std::wstring &path, std::uint64_t offset,
                      std::uint64_t bytes, std::wstring *error) {
    if (!file_.open(path)) {
        setError(error, L"Cannot open ext image: " + io::lastError());
        return false;
    }
    if (offset > file_.size() || bytes > file_.size() - offset) {
        setError(error, L"The ext partition is outside the image.");
        return false;
    }
    offset_ = offset;
    bytes_ = bytes;
    return true;
}

std::uint64_t FileSource::size() const {
    return bytes_;
}

bool FileSource::read(std::uint64_t relative, void *output,
                      std::size_t bytes, std::wstring *error) const {
    if (relative > bytes_ || bytes > bytes_ - relative) {
        setError(error, L"An ext structure points outside its partition.");
        return false;
    }
    if (file_.read(offset_ + relative, output, bytes)) return true;
    setError(error, L"Cannot read the ext partition: " + io::lastError());
    return false;
}

bool FileSystem::open(const std::wstring &path, std::uint64_t offset,
                      std::uint64_t bytes, std::wstring *error) {
    auto source = std::make_unique<FileSource>();
    if (!source->open(path, offset, bytes, error)) return false;
    reader_ = source.get();
    ownedReader_ = std::move(source);
    return loadGeometry(bytes, error);
}

bool FileSystem::open(RandomAccessSource &source, std::wstring *error) {
    reader_ = &source;
    ownedReader_.reset();
    return loadGeometry(source.size(), error);
}

bool FileSystem::loadGeometry(std::uint64_t bytes, std::wstring *error) {
    std::array<std::uint8_t, 1024> super{};
    if (!reader_->read(1024, super.data(), super.size(), error) ||
        u16(super.data() + 56) != 0xef53) {
        setError(error, L"The partition is not an ext2/3/4 filesystem.");
        return false;
    }
    const std::uint32_t shift = u32(super.data() + 24);
    blockSize_ = shift <= 6 ? 1024U << shift : 0;
    inodesPerGroup_ = u32(super.data() + 40);
    inodeSize_ = u16(super.data() + 88);
    if (!inodeSize_) inodeSize_ = 128;
    firstBlock_ = u32(super.data() + 20);
    const std::uint32_t incompat = u32(super.data() + 96);
    descriptorSize_ = incompat & 0x80 ? u16(super.data() + 254) : 32;
    if (descriptorSize_ < 32) descriptorSize_ = 32;
    totalBytes_ = static_cast<std::uint64_t>(u32(super.data() + 4)) *
                  blockSize_;
    label_.assign(reinterpret_cast<const char *>(super.data() + 120), 16);
    const std::size_t labelEnd = label_.find('\0');
    if (labelEnd != std::string::npos) label_.resize(labelEnd);
    uuid_.clear();
    static constexpr char digits[] = "0123456789abcdef";
    for (std::size_t index = 104; index < 120; ++index) {
        uuid_.push_back(digits[super[index] >> 4]);
        uuid_.push_back(digits[super[index] & 15]);
    }
    if (!blockSize_ || !inodesPerGroup_ || inodeSize_ < 128 ||
        inodeSize_ > blockSize_ || descriptorSize_ > blockSize_ ||
        totalBytes_ > bytes) {
        setError(error, L"The ext superblock geometry is invalid.");
        return false;
    }
    return true;
}

Info FileSystem::info() const {
    return {blockSize_, inodeSize_, totalBytes_, label_, uuid_};
}

bool FileSystem::inode(std::uint32_t number,
                       std::vector<std::uint8_t> *node,
                       std::wstring *error) const {
    if (!number) return false;
    const std::uint64_t group = (number - 1) / inodesPerGroup_;
    const std::uint64_t index = (number - 1) % inodesPerGroup_;
    std::vector<std::uint8_t> descriptor(descriptorSize_);
    const std::uint64_t descriptorOffset =
        static_cast<std::uint64_t>(firstBlock_ + 1) * blockSize_ +
        group * descriptorSize_;
    if (!reader_->read(descriptorOffset, descriptor.data(), descriptor.size(),
                       error))
        return false;
    std::uint64_t table = u32(descriptor.data() + 8);
    if (descriptorSize_ >= 44)
        table |= static_cast<std::uint64_t>(u32(descriptor.data() + 40)) << 32;
    node->resize(inodeSize_);
    return reader_->read(table * blockSize_ + index * inodeSize_, node->data(),
                         node->size(), error);
}

bool FileSystem::stat(std::uint32_t number, std::uint16_t *mode,
                      std::uint64_t *size, std::wstring *error,
                      std::uint32_t *modified) const {
    std::vector<std::uint8_t> node;
    if (!inode(number, &node, error)) return false;
    *mode = u16(node.data());
    if (modified) *modified = u32(node.data() + 16);
    *size = u32(node.data() + 4);
    if (node.size() >= 112)
        *size |= static_cast<std::uint64_t>(u32(node.data() + 108)) << 32;
    return true;
}

}  // namespace kiki::native::ext::detail
