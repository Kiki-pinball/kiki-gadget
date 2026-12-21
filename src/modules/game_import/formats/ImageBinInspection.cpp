#include "Formats.h"

#include "FormatSupport.h"
#include "modules/game_import/images/ImageTools.h"
#include "platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <vector>

namespace kiki::native::formats {

bool imageBin(const std::wstring &imagePath,
              const std::wstring &standalonePath, bool showStrings,
              std::wstring *output, std::wstring *error) {
    if (!output) return false;
    constexpr size_t maximum = 2 << 20;
    std::vector<std::uint8_t> head;
    const bool read = standalonePath.empty()
        ? imagetools::readGameFileHead(imagePath, "image.bin", maximum, &head,
                                       error)
        : detail::readPrefix(standalonePath, maximum, &head, error);
    if (!read) return false;
    if (head.size() < 0xb0 ||
        std::all_of(head.begin(), head.begin() + 16,
                    [](std::uint8_t value) { return value == 0xff; })) {
        detail::setError(error, L"image.bin is not the Spike 2 container format; Spike 1 uses a different unidentified layout.");
        return false;
    }
    const std::uint64_t header = detail::u64(head.data());
    const std::uint64_t stringsStart = detail::u64(head.data() + 8);
    const std::uint64_t offsetsEnd = detail::u64(head.data() + 16);
    const std::uint64_t offsetsStart = detail::u64(head.data() + 24);
    const std::uint64_t recordsStart = detail::u64(head.data() + 32);
    const std::uint64_t idsStart = detail::u64(head.data() + 40);
    if (header > head.size() || stringsStart > head.size() ||
        stringsStart + 8 > head.size() || idsStart > recordsStart ||
        recordsStart > offsetsStart || offsetsStart > offsetsEnd ||
        offsetsEnd > stringsStart) {
        detail::setError(error,
                         L"The image.bin section map is outside the inspected prefix.");
        return false;
    }
    std::vector<std::string> strings;
    size_t cursor = static_cast<size_t>(stringsStart + 8);
    while (cursor < head.size()) {
        const auto end = std::find(head.begin() + cursor, head.end(), 0);
        if (end == head.end()) break;
        const size_t stop = static_cast<size_t>(end - head.begin());
        const bool printable = std::all_of(
            head.begin() + cursor, end, [](std::uint8_t character) {
                return (character >= 32 && character < 127) ||
                       character == 9 || character == 10 || character == 13;
            });
        if (stop != cursor && !printable) break;
        strings.emplace_back(
            reinterpret_cast<const char *>(head.data() + cursor),
            stop - cursor);
        cursor = stop + 1;
    }
    std::wostringstream text;
    text << L"image.bin container\r\n"
         << L"  header             0x00      .. 0x" << std::hex << header
         << std::dec << L" (" << header << L" bytes)\r\n"
         << L"  id array           0x" << std::hex << idsStart << L".. 0x"
         << recordsStart << std::dec << L" " << (recordsStart - idsStart) / 8
         << L" entries (= 5 x " << (recordsStart - idsStart) / 40 << L")\r\n"
         << L"  32-byte records    0x" << std::hex << recordsStart << L".. 0x"
         << offsetsStart << std::dec << L" " << detail::u32(head.data() + 0x50)
         << L" records\r\n"
         << L"  offset table       0x" << std::hex << offsetsStart << L".. 0x"
         << offsetsEnd << std::dec << L" " << detail::u32(head.data() + 0x54)
         << L" offsets\r\n"
         << L"  string table       0x" << std::hex << stringsStart << L".. 0x"
         << cursor << std::dec << L" " << strings.size() << L" strings\r\n"
         << L"  payload            0x" << std::hex << cursor << std::dec
         << L".. EOF (unidentified format)\r\n"
         << L"  size-4=" << detail::u64(head.data() + 0x38)
         << L" length2=" << detail::u64(head.data() + 0x40)
         << L" n_groups=" << detail::u32(head.data() + 0x5c)
         << L" f0x60=" << detail::u32(head.data() + 0x60) << L"\r\n";
    if (showStrings) {
        text << L"\r\n";
        for (const auto &value : strings) text << wide(value) << L"\r\n";
    }
    *output = text.str();
    return true;
}

}  // namespace kiki::native::formats
