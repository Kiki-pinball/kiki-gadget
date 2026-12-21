#pragma once

#include "VpmuSupport.h"
#include <string_view>

namespace kiki::native::vpmu_support {

// One immutable Rush LE 1.19.0 card. Keep the URL, range, hash and layout
// together. Never substitute the latest card from the game catalog.
inline constexpr char url[] =
    "https://f002.backblazeb2.com/file/gamecode/rush_37_1.19.0_1782521345299466394/"
    "rush_le-1_19_0.Release.16G.sdcard.raw.zip";
inline constexpr std::size_t prefixBytes = 63832179;
inline constexpr char prefixHash[] = "ae1252481c103a5f7ef4a887ad2042b244c8bb3f989556ae6dc5b6efc0bd3ff3";
inline constexpr std::size_t deflateStart = 115;
inline constexpr std::size_t rootStart = 12u << 20;
inline constexpr std::size_t rootEnd = 348u << 20;

inline bool correctRange(unsigned status, std::string_view range) {
    return status == 206 && range == "bytes 0-63832178/10685490022";
}

inline bool appendChunk(Prefix &bytes, const char *data, std::size_t size) {
    if (bytes.size() > prefixBytes || size > prefixBytes - bytes.size()) return false;
    bytes.insert(bytes.end(), data, data + size);
    return true;
}

inline bool report(const extract::ProgressCallback &progress, unsigned percent,
                   const wchar_t *phase, std::wstring &error) {
    if (!progress || progress({percent, phase, L""})) return true;
    error = L"SPIKE 2 support download cancelled.";
    return false;
}

}  // namespace kiki::native::vpmu_support
