#include "ExtDetail.h"

#include <algorithm>
#include <array>

namespace kiki::native::ext::detail {

bool FileSystem::readFile(std::uint32_t number,
                          std::vector<std::uint8_t> *output,
                          std::wstring *error) const {
    std::vector<std::uint8_t> node;
    if (!inode(number, &node, error)) return false;
    std::uint64_t size = u32(node.data() + 4);
    if (node.size() >= 112)
        size |= static_cast<std::uint64_t>(u32(node.data() + 108)) << 32;
    if (size > 256ULL * 1024 * 1024) {
        setError(error, L"An ext metadata read exceeds its safe memory limit.");
        return false;
    }
    output->assign(static_cast<std::size_t>(size), 0);
    std::vector<Extent> extents;
    if (!blockList(node, &extents, error)) return false;
    for (const Extent &extent : extents) {
        const std::uint64_t position =
            static_cast<std::uint64_t>(extent.logical) * blockSize_;
        if (!extent.initialized || position >= size) continue;
        const std::uint64_t amount = std::min<std::uint64_t>(
            static_cast<std::uint64_t>(extent.count) * blockSize_,
            size - position);
        if (!reader_->read(extent.physical * blockSize_,
                           output->data() + position,
                           static_cast<std::size_t>(amount), error))
            return false;
    }
    return true;
}

bool FileSystem::readFileHead(std::uint32_t number, std::size_t maximum,
                              std::vector<std::uint8_t> *output,
                              std::wstring *error) const {
    std::vector<std::uint8_t> node;
    if (!inode(number, &node, error)) return false;
    std::uint64_t size = u32(node.data() + 4);
    if (node.size() >= 112)
        size |= static_cast<std::uint64_t>(u32(node.data() + 108)) << 32;
    const std::size_t wanted = static_cast<std::size_t>(
        std::min<std::uint64_t>(size, maximum));
    output->assign(wanted, 0);
    std::vector<Extent> extents;
    if (!blockList(node, &extents, error)) return false;
    for (const Extent &extent : extents) {
        const std::uint64_t position =
            static_cast<std::uint64_t>(extent.logical) * blockSize_;
        if (!extent.initialized || position >= wanted) continue;
        const std::uint64_t amount = std::min<std::uint64_t>(
            static_cast<std::uint64_t>(extent.count) * blockSize_,
            wanted - position);
        if (!reader_->read(extent.physical * blockSize_,
                           output->data() + position,
                           static_cast<std::size_t>(amount), error))
            return false;
    }
    return true;
}

#ifdef _WIN32
bool FileSystem::streamFile(std::uint32_t number, HANDLE output,
                            std::uint64_t *fileBytes,
                            std::wstring *error) const {
    return streamFile(
        number,
        [&](const std::uint8_t *data, std::size_t bytes) {
            DWORD done = 0;
            if (WriteFile(output, data, static_cast<DWORD>(bytes), &done,
                          nullptr) && done == bytes)
                return true;
            setError(error, L"Cannot write an extracted file: " +
                                windowsError(GetLastError()));
            return false;
        },
        fileBytes, error);
}
#endif

bool FileSystem::streamFile(std::uint32_t number, const ByteSink &sink,
                            std::uint64_t *fileBytes,
                            std::wstring *error) const {
    std::vector<std::uint8_t> node;
    if (!inode(number, &node, error)) return false;
    std::uint64_t size = u32(node.data() + 4);
    if (node.size() >= 112)
        size |= static_cast<std::uint64_t>(u32(node.data() + 108)) << 32;
    std::vector<Extent> extents;
    if (!blockList(node, &extents, error)) return false;
    std::vector<std::uint8_t> buffer(1024 * 1024);
    std::uint64_t written = 0;
    const auto deliver = [&](std::size_t chunk) {
        if (sink(buffer.data(), chunk)) return true;
        if (error && error->empty())
            *error = L"Reading an ext file was stopped.";
        return false;
    };
    const auto zeros = [&](std::uint64_t amount) {
        std::fill(buffer.begin(), buffer.end(), 0);
        while (amount) {
            const std::size_t chunk = static_cast<std::size_t>(
                std::min<std::uint64_t>(amount, buffer.size()));
            if (!deliver(chunk)) return false;
            amount -= chunk;
            written += chunk;
        }
        return true;
    };
    for (const Extent &extent : extents) {
        const std::uint64_t position =
            static_cast<std::uint64_t>(extent.logical) * blockSize_;
        if (position >= size) continue;
        if (position < written) {
            setError(error, L"An ext file has overlapping or unsorted extents.");
            return false;
        }
        if (position > written && !zeros(position - written)) return false;
        const std::uint64_t amount = std::min<std::uint64_t>(
            static_cast<std::uint64_t>(extent.count) * blockSize_,
            size - position);
        if (!extent.initialized) {
            if (!zeros(amount)) return false;
            continue;
        }
        std::uint64_t consumed = 0;
        while (consumed < amount) {
            const std::size_t chunk = static_cast<std::size_t>(
                std::min<std::uint64_t>(amount - consumed, buffer.size()));
            if (!reader_->read(extent.physical * blockSize_ + consumed,
                               buffer.data(), chunk, error) ||
                !deliver(chunk))
                return false;
            consumed += chunk;
            written += chunk;
        }
    }
    if (written < size && !zeros(size - written)) return false;
    *fileBytes = size;
    return true;
}

bool FileSystem::readLink(std::uint32_t number,
                          std::vector<std::uint8_t> *output,
                          std::wstring *error) const {
    std::vector<std::uint8_t> node;
    if (!inode(number, &node, error)) return false;
    const std::uint64_t size = u32(node.data() + 4);
    if (size < 60 && 40 + size <= node.size()) {
        output->assign(node.begin() + 40, node.begin() + 40 + size);
        return true;
    }
    return readFile(number, output, error);
}

}  // namespace kiki::native::ext::detail
