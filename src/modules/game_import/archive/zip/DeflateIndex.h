#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace kiki::native::zip::detail {
struct Huffman {
    std::array<unsigned, 16> count{};
    std::vector<unsigned> symbols;
};

// Restart between symbols, including in the middle of a long Huffman block.
// Stored blocks are at most 65535 bytes, so we can wait for their end.
struct DeflatePoint {
    std::uint64_t position = 0, input = 0;
    unsigned skipBits = 0;
    bool last = false;
    Huffman literal, distance;
    // Leave the history empty for the large zero-filled regions of SD cards.
    std::vector<std::uint8_t> history;
};
using DeflateIndex = std::vector<DeflatePoint>;
inline constexpr std::uint64_t pointSpacing = 4ULL << 20;
} // namespace kiki::native::zip::detail
