#include "ExtDetail.h"

#include <algorithm>

namespace kiki::native::ext::detail {

bool FileSystem::extentNode(const std::vector<std::uint8_t> &node,
                            std::vector<Extent> *output, unsigned budget,
                            std::wstring *error) const {
    if (node.size() < 12 || u16(node.data()) != 0xf30a || !budget) {
        setError(error, L"An ext extent tree is malformed or too deep.");
        return false;
    }
    const std::uint16_t entries = u16(node.data() + 2);
    const std::uint16_t maximum = u16(node.data() + 4);
    const std::uint16_t depth = u16(node.data() + 6);
    if (entries > maximum || 12ULL + entries * 12ULL > node.size()) {
        setError(error, L"An ext extent node has invalid geometry.");
        return false;
    }
    for (unsigned index = 0; index < entries; ++index) {
        const std::uint8_t *record = node.data() + 12 + index * 12;
        if (!depth) {
            const std::uint16_t encoded = u16(record + 4);
            const bool initialized = encoded <= 32768;
            const std::uint32_t count = initialized ? encoded : encoded - 32768;
            if (!count) continue;
            output->push_back({
                u32(record),
                (static_cast<std::uint64_t>(u16(record + 6)) << 32) |
                    u32(record + 8),
                count, initialized});
        } else {
            const std::uint64_t block =
                (static_cast<std::uint64_t>(u16(record + 8)) << 32) |
                u32(record + 4);
            std::vector<std::uint8_t> child(blockSize_);
            if (!reader_->read(block * blockSize_, child.data(), child.size(),
                               error) ||
                !extentNode(child, output, budget - 1, error))
                return false;
        }
    }
    return true;
}

bool FileSystem::indirect(std::uint32_t block, unsigned level,
                          std::vector<std::uint32_t> *blocks,
                          std::size_t maximum, std::wstring *error) const {
    if (!block) return true;
    if (!level || blocks->size() >= maximum) return false;
    std::vector<std::uint8_t> pointers(blockSize_);
    if (!reader_->read(static_cast<std::uint64_t>(block) * blockSize_,
                       pointers.data(), pointers.size(), error))
        return false;
    for (std::size_t offset = 0; offset < pointers.size(); offset += 4) {
        const std::uint32_t next = u32(pointers.data() + offset);
        if (level == 1) {
            blocks->push_back(next);
        } else if (!next) {
            std::size_t holes = 1;
            for (unsigned inner = 1; inner < level; ++inner) {
                if (holes > maximum / (blockSize_ / 4)) {
                    holes = maximum;
                    break;
                }
                holes *= blockSize_ / 4;
            }
            blocks->insert(blocks->end(),
                           std::min(holes, maximum - blocks->size()), 0);
        } else if (!indirect(next, level - 1, blocks, maximum, error)) {
            return false;
        }
        if (blocks->size() >= maximum) break;
    }
    return true;
}

bool FileSystem::blockList(const std::vector<std::uint8_t> &node,
                           std::vector<Extent> *output,
                           std::wstring *error) const {
    output->clear();
    if (node.size() < 112) return false;
    if (u32(node.data() + 32) & 0x80000) {
        std::vector<std::uint8_t> root(node.begin() + 40, node.begin() + 100);
        if (!extentNode(root, output, 8, error)) return false;
    } else {
        std::vector<std::uint32_t> blocks;
        blocks.reserve(12);
        for (unsigned index = 0; index < 12; ++index)
            blocks.push_back(u32(node.data() + 40 + index * 4));
        const std::size_t maximum =
            static_cast<std::size_t>(totalBytes_ / blockSize_);
        if (!indirect(u32(node.data() + 88), 1, &blocks, maximum, error) ||
            !indirect(u32(node.data() + 92), 2, &blocks, maximum, error) ||
            !indirect(u32(node.data() + 96), 3, &blocks, maximum, error))
            return false;
        for (std::size_t index = 0; index < blocks.size(); ++index)
            if (blocks[index])
                output->push_back({static_cast<std::uint32_t>(index),
                                   blocks[index], 1, true});
    }
    std::sort(output->begin(), output->end(),
              [](const Extent &left, const Extent &right) {
                  return left.logical < right.logical;
              });
    return true;
}

}  // namespace kiki::native::ext::detail
