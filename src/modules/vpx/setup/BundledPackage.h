#pragma once

#include <windows.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace kiki::native::bundled_package {
namespace fs = std::filesystem;

// candidate.py writes the ZIP immediately before this 48-byte footer.
// Signing appends the certificate table afterwards.
struct Package {
    fs::path image;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::string digest;

    bool copyTo(const fs::path &path) const {
        std::ifstream input(image, std::ios::binary);
        if (!size || !input.seekg(offset)) return false;
        std::ofstream output(path, std::ios::binary);
        std::array<char, 65536> buffer;
        for (auto left = size; left;) {
            const auto n = left < buffer.size() ? left : buffer.size();
            if (!input.read(buffer.data(), n) || !output.write(buffer.data(), n)) return false;
            left -= n;
        }
        output.close();
        return output.good();
    }
};

inline Package read(const fs::path &image) {
    std::ifstream input(image, std::ios::binary | std::ios::ate);
    if (!input) return {};
    const auto bytes = static_cast<std::uint64_t>(input.tellg());
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!input.seekg(0).read(reinterpret_cast<char *>(&dos), sizeof dos) ||
        dos.e_magic != IMAGE_DOS_SIGNATURE ||
        !input.seekg(dos.e_lfanew).read(reinterpret_cast<char *>(&nt), sizeof nt) ||
        nt.Signature != IMAGE_NT_SIGNATURE) return {};
    const auto cert = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_SECURITY];
    const auto end = cert.VirtualAddress ? cert.VirtualAddress : bytes;
    if (end < 48 || end + cert.Size != bytes) return {};
    std::array<unsigned char, 32> hash;
    std::uint64_t size = 0;
    char magic[8];
    if (!input.seekg(end - 48).read(reinterpret_cast<char *>(hash.data()), hash.size()) ||
        !input.read(reinterpret_cast<char *>(&size), sizeof size) ||
        !input.read(magic, sizeof magic) || std::string_view(magic, 8) != "KIKIZIP1" ||
        !size || size > end - 48 || size > (256ULL << 20)) return {};
    Package result{image, end - 48 - size, size, {}};
    constexpr char digits[] = "0123456789abcdef";
    for (auto b : hash) {
        result.digest += digits[b >> 4];
        result.digest += digits[b & 15];
    }
    return result;
}

inline const Package &current() {
    static const auto package = [] {
        std::wstring image(32768, 0);
        const auto length = GetModuleFileNameW(nullptr, image.data(), static_cast<DWORD>(image.size()));
        if (!length || length >= image.size()) return Package{};
        image.resize(length);
        return read(image);
    }();
    return package;
}
} // namespace kiki::native::bundled_package
