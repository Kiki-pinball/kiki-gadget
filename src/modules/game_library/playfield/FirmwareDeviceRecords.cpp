#include "FirmwareDeviceRecords.h"

#include <cstdint>
#include <filesystem>
#include <fstream>

namespace kiki::game_library::playfield {
namespace {

struct Segment {
    std::uint64_t address;
    size_t offset;
    size_t size;
    bool executable;
};

class Elf {
public:
    explicit Elf(const std::wstring &path) {
        std::ifstream stream(std::filesystem::path(path), std::ios::binary | std::ios::ate);
        const auto length = stream.tellg();
        // Firmware executables are small; never read an image.bin disk image here.
        if (length < 64 || length > 256 * 1024 * 1024) return;
        bytes.resize(static_cast<size_t>(length));
        stream.seekg(0);
        if (!stream.read(reinterpret_cast<char *>(bytes.data()), length)) return;
        if (read(0, 4) != 0x464c457f || read(5, 1) != 1 || read(6, 1) != 1)
            return;
        const auto elfClass = read(4, 1);
        if (elfClass != 1 && elfClass != 2) return;
        pointerSize = elfClass == 1 ? 4 : 8;
        const auto machine = read(18, 2);
        if (machine != (is32() ? 40u : 183u)) return;
        const auto offset = read(is32() ? 28 : 32, pointerSize);
        const auto stride = read(is32() ? 42 : 54, 2);
        const auto count = read(is32() ? 44 : 56, 2);
        if (stride < (is32() ? 32u : 56u) || !count || count > 1024 ||
            !range(offset, stride * count)) return;
        for (size_t i = 0; i < count; ++i) {
            const auto header = offset + i * stride;
            if (read(header, 4) != 1) continue;
            const auto file = read(header + (is32() ? 4 : 8), pointerSize);
            const auto address = read(header + (is32() ? 8 : 16), pointerSize);
            const auto size = read(header + (is32() ? 16 : 32), pointerSize);
            const auto flags = read(header + (is32() ? 24 : 4), 4);
            if (!range(file, size) || address > UINT64_MAX - size) {
                segments.clear();
                return;
            }
            segments.push_back({address, static_cast<size_t>(file),
                                static_cast<size_t>(size), (flags & 1) != 0});
        }
    }

    bool is32() const { return pointerSize == 4; }
    size_t masterStride() const { return is32() ? 0x30 : 0x50; }
    size_t keyOffset() const { return pointerSize * 4; }
    bool range(std::uint64_t offset, std::uint64_t size) const {
        return offset <= bytes.size() && size <= bytes.size() - offset;
    }
    std::uint64_t read(std::uint64_t offset, size_t size) const {
        if (!range(offset, size)) return 0;
        std::uint64_t result = 0;
        for (size_t i = 0; i < size; ++i)
            result |= std::uint64_t(bytes[static_cast<size_t>(offset) + i]) << (8 * i);
        return result;
    }
    size_t fileOffset(std::uint64_t address, size_t size) const {
        for (const auto &segment : segments)
            if (address >= segment.address && address - segment.address <= segment.size &&
                size <= segment.size - (address - segment.address))
                return segment.offset + static_cast<size_t>(address - segment.address);
        return bytes.size();
    }
    bool stringAt(std::uint64_t address, std::wstring *result = nullptr) const {
        if (!address) return false;
        std::wstring value;
        // Names may contain UTF-8. Validate it, including overlong/surrogate forms.
        for (size_t i = 0; i < 128;) {
            if (address > UINT64_MAX - i) return false;
            const auto offset = fileOffset(address + i, 1);
            if (offset == bytes.size()) return false;
            const auto first = bytes[offset];
            if (!first) {
                if (result) *result = value;
                return !value.empty();
            }
            unsigned count = first < 0x80 ? 1 : first >= 0xc2 && first <= 0xdf ? 2 :
                first >= 0xe0 && first <= 0xef ? 3 : first >= 0xf0 && first <= 0xf4 ? 4 : 0;
            if (!count || i + count >= 128 || fileOffset(address + i, count) != offset)
                return false;
            std::uint32_t code = first & (count == 1 ? 0x7f : (1u << (7 - count)) - 1);
            for (unsigned j = 1; j < count; ++j) {
                const auto next = bytes[offset + j];
                if ((next & 0xc0) != 0x80) return false;
                code = (code << 6) | (next & 0x3f);
            }
            if (code < 32 || code == 127 || (count == 2 && code < 0x80) ||
                (count == 3 && code < 0x800) || (count == 4 && code < 0x10000) ||
                (code >= 0xd800 && code <= 0xdfff) || code > 0x10ffff) return false;
            if (sizeof(wchar_t) == 2 && code > 0xffff) {
                code -= 0x10000;
                value += static_cast<wchar_t>(0xd800 + (code >> 10));
                value += static_cast<wchar_t>(0xdc00 + (code & 0x3ff));
            } else value += static_cast<wchar_t>(code);
            i += count;
        }
        return false;
    }
    bool masterRecord(size_t offset) const {
        const auto key = offset + keyOffset();
        if (!stringAt(read(offset, pointerSize)) || read(key + 4, 2) > 3 ||
            read(key, 2) > 32) return false;
        const auto nameStruct = fileOffset(read(offset + pointerSize, pointerSize), pointerSize);
        return nameStruct < bytes.size() && stringAt(read(nameStruct, pointerSize));
    }

    size_t pointerSize = 0;
    std::vector<unsigned char> bytes;
    std::vector<Segment> segments;
};

}  // namespace

std::vector<FirmwareDeviceRecord> firmwareLampRecords(const std::wstring &gamePath) {
    const Elf elf(gamePath);
    std::vector<FirmwareDeviceRecord> result;
    size_t tables = 0;
    for (const auto &segment : elf.segments) {
        if (segment.executable) continue;
        const auto end = segment.offset + segment.size;
        const auto stride = elf.masterStride();
        for (size_t start = segment.offset; start <= end && stride <= end - start;) {
            size_t count = 0;
            while (count < 8000 && count * stride <= end - start &&
                   stride <= end - start - count * stride &&
                   elf.masterRecord(start + count * stride)) ++count;
            // Match a whole table, not isolated pointer-shaped asset bytes.
            if (count < 64) { start += elf.pointerSize; continue; }
            if (++tables > 1) return {};  // Ambiguous tables must not silently mix editions.
            for (size_t i = 0; i < count; ++i) {
                const auto record = start + i * stride;
                const auto key = record + elf.keyOffset();
                if (elf.read(key + 4, 2) != 3) continue;
                FirmwareDeviceRecord device;
                const auto nameStruct = elf.fileOffset(
                    elf.read(record + elf.pointerSize, elf.pointerSize), elf.pointerSize);
                if (!elf.stringAt(elf.read(nameStruct, elf.pointerSize), &device.name)) continue;
                if (!elf.stringAt(elf.read(record + elf.pointerSize * 3, elf.pointerSize),
                                  &device.imageLabel)) continue;
                device.x = static_cast<unsigned>(elf.read(key + 12, 2));
                device.y = static_cast<unsigned>(elf.read(key + 14, 2));
                if (!device.x && !device.y) continue;
                device.matrixGroup = static_cast<int>(elf.read(key, 2));
                device.index = static_cast<int>(elf.read(key + 2, 2));
                result.push_back(std::move(device));
            }
            start += count * stride;
        }
    }
    return result;
}

}  // namespace kiki::game_library::playfield
