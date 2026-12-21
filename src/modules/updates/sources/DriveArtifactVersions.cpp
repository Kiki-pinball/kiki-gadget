#include "DriveArtifactDetail.h"

#include <algorithm>
#include <charconv>

namespace kiki::native::drive_artifact::detail {

std::string lowerAscii(std::string_view value) {
    std::string result(value);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char character) {
                       return character >= 'A' && character <= 'Z'
                           ? static_cast<char>(character - 'A' + 'a')
                           : static_cast<char>(character);
                   });
    return result;
}

bool validDriveFileId(std::string_view value) {
    return value.size() >= 10 && value.size() <= 128 &&
        std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return (character >= 'a' && character <= 'z') ||
                   (character >= 'A' && character <= 'Z') ||
                   (character >= '0' && character <= '9') ||
                   character == '_' || character == '-';
        });
}

bool unsignedNumber(std::string_view value, std::uint64_t *number) {
    if (!number || value.empty()) return false;
    std::uint64_t parsed = 0;
    const auto conversion = std::from_chars(
        value.data(), value.data() + value.size(), parsed);
    if (conversion.ec != std::errc{} ||
        conversion.ptr != value.data() + value.size())
        return false;
    *number = parsed;
    return true;
}

bool validShortCommit(std::string_view value) {
    return value.size() >= 7 && value.size() <= 40 &&
        std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return (character >= '0' && character <= '9') ||
                   (character >= 'a' && character <= 'f') ||
                   (character >= 'A' && character <= 'F');
        });
}

bool dottedVersion(std::string_view value,
                   std::vector<std::uint64_t> *version) {
    if (!version || value.empty()) return false;
    version->clear();
    size_t cursor = 0;
    while (cursor < value.size()) {
        const size_t separator = value.find('.', cursor);
        const std::string_view part = value.substr(
            cursor, separator == std::string_view::npos
                        ? value.size() - cursor : separator - cursor);
        std::uint64_t parsed = 0;
        if (!unsignedNumber(part, &parsed)) return false;
        version->push_back(parsed);
        if (separator == std::string_view::npos) break;
        cursor = separator + 1;
    }
    return !version->empty();
}

bool containsEveryAscii(
    std::string_view value,
    std::initializer_list<std::string_view> required) {
    const std::string comparable = lowerAscii(value);
    return std::all_of(required.begin(), required.end(),
                       [&](std::string_view token) {
                           return comparable.find(lowerAscii(token)) !=
                                  std::string::npos;
                       });
}

bool versionAfterMarker(std::string_view value,
                        std::vector<std::uint64_t> *version,
                        std::string_view *versionText,
                        size_t *versionEnd) {
    for (size_t marker = 0; marker + 1 < value.size(); ++marker) {
        if (value[marker] != 'v' && value[marker] != 'V') continue;
        if (marker > 0) {
            const unsigned char previous = value[marker - 1];
            if ((previous >= 'a' && previous <= 'z') ||
                (previous >= 'A' && previous <= 'Z') ||
                (previous >= '0' && previous <= '9'))
                continue;
        }
        const unsigned char first = value[marker + 1];
        if (first < '0' || first > '9') continue;
        size_t end = marker + 1;
        while (end < value.size()) {
            const unsigned char character = value[end];
            if ((character < '0' || character > '9') && character != '.')
                break;
            ++end;
        }
        const std::string_view text =
            value.substr(marker + 1, end - marker - 1);
        if (!dottedVersion(text, version)) continue;
        if (versionText) *versionText = text;
        if (versionEnd) *versionEnd = end;
        return true;
    }
    return false;
}

bool eightDigitDateAfter(std::string_view value, size_t cursor,
                         std::uint64_t *date) {
    while (cursor < value.size()) {
        while (cursor < value.size() &&
               (value[cursor] < '0' || value[cursor] > '9'))
            ++cursor;
        const size_t start = cursor;
        while (cursor < value.size() &&
               value[cursor] >= '0' && value[cursor] <= '9')
            ++cursor;
        if (cursor - start == 8 &&
            unsignedNumber(value.substr(start, 8), date))
            return true;
    }
    return false;
}

bool between(std::string_view name, std::string_view prefix,
             std::string_view suffix, std::string_view *middle) {
    const std::string comparable = lowerAscii(name);
    const std::string lowerPrefix = lowerAscii(prefix);
    const std::string lowerSuffix = lowerAscii(suffix);
    if (comparable.rfind(lowerPrefix, 0) != 0 ||
        comparable.size() <= lowerPrefix.size() + lowerSuffix.size() ||
        comparable.substr(comparable.size() - lowerSuffix.size()) != lowerSuffix)
        return false;
    *middle = name.substr(prefix.size(),
                          name.size() - prefix.size() - suffix.size());
    return true;
}

}  // namespace kiki::native::drive_artifact::detail
