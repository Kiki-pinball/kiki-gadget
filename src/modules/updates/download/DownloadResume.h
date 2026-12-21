#pragma once

#include <cctype>
#include <cstdint>
#include <cwctype>
#include <string>
#include <string_view>

/* Pure resume arithmetic for large ranged downloads. Nothing here touches
 * WinHTTP or the file system so the decisions can be unit-tested without a
 * network and reused by any transport that speaks HTTP ranges. */
namespace kiki::native::download_detail {

constexpr unsigned kHttpOk = 200;
constexpr unsigned kHttpPartialContent = 206;

/* The request header that asks the server to continue after the bytes we
 * already hold. An open-ended range keeps the request valid even when the
 * total size is not yet known locally. */
inline std::wstring rangeHeaderFrom(std::uint64_t partialBytes) {
    return L"Range: bytes=" + std::to_wstring(partialBytes) + L"-";
}

struct ContentRange {
    std::uint64_t start = 0;
    std::uint64_t end = 0;
    std::uint64_t total = 0;
    bool hasRange = false;  // "start-end" was present (not "*")
    bool hasTotal = false;  // total was a number (not "*")
};

namespace resume_detail {

inline std::wstring_view trimSpaces(std::wstring_view text) {
    while (!text.empty() && std::iswspace(text.front())) text.remove_prefix(1);
    while (!text.empty() && std::iswspace(text.back())) text.remove_suffix(1);
    return text;
}

inline bool parseUnsigned(std::wstring_view digits, std::uint64_t *value) {
    if (digits.empty()) return false;
    std::uint64_t parsed = 0;
    for (wchar_t character : digits) {
        if (character < L'0' || character > L'9') return false;
        const std::uint64_t digit = static_cast<std::uint64_t>(character - L'0');
        if (parsed > (UINT64_MAX - digit) / 10) return false;
        parsed = parsed * 10 + digit;
    }
    *value = parsed;
    return true;
}

}  // namespace resume_detail

// Parses "bytes 100-999/1000", an unknown total ("bytes 100-999/" then "*")
// and the 416 form ("bytes " then "*/1000"). Returns false on any other
// shape so a caller never resumes on a header it did not understand.
inline bool parseContentRange(std::wstring_view header, ContentRange *out) {
    using resume_detail::parseUnsigned;
    using resume_detail::trimSpaces;
    if (!out) return false;
    ContentRange parsed;
    std::wstring_view text = trimSpaces(header);
    constexpr std::wstring_view unit = L"bytes";
    if (text.size() <= unit.size()) return false;
    for (std::size_t index = 0; index < unit.size(); ++index)
        if (std::towlower(text[index]) != unit[index]) return false;
    text.remove_prefix(unit.size());
    if (!std::iswspace(text.front())) return false;
    text = trimSpaces(text);

    const std::size_t slash = text.find(L'/');
    if (slash == std::wstring_view::npos) return false;
    const std::wstring_view range = trimSpaces(text.substr(0, slash));
    const std::wstring_view total = trimSpaces(text.substr(slash + 1));
    if (range.empty() || total.empty()) return false;

    if (range != L"*") {
        const std::size_t dash = range.find(L'-');
        if (dash == std::wstring_view::npos) return false;
        if (!parseUnsigned(range.substr(0, dash), &parsed.start) ||
            !parseUnsigned(range.substr(dash + 1), &parsed.end) ||
            parsed.end < parsed.start)
            return false;
        parsed.hasRange = true;
    }
    if (total != L"*") {
        if (!parseUnsigned(total, &parsed.total)) return false;
        parsed.hasTotal = true;
        if (parsed.hasRange && parsed.end >= parsed.total) return false;
    }
    if (!parsed.hasRange && !parsed.hasTotal) return false;
    *out = parsed;
    return true;
}

enum class ResumeDecision { Resume, Restart };

/* A resume is only safe when we asked for a range, the server honoured it
 * with 206, and the range it returned begins exactly where our partial file
 * ends. Everything else (a plain 200, a missing or foreign Content-Range)
 * restarts from zero so the file never gets a misaligned tail. */
inline ResumeDecision decideResume(std::uint64_t partSize, unsigned status,
                                   bool haveContentRange,
                                   std::uint64_t contentRangeStart) {
    if (!partSize) return ResumeDecision::Restart;
    if (status != kHttpPartialContent) return ResumeDecision::Restart;
    if (!haveContentRange) return ResumeDecision::Restart;
    return contentRangeStart == partSize ? ResumeDecision::Resume
                                         : ResumeDecision::Restart;
}

/* Hex digests compare case-insensitively; servers and tools disagree on the
 * letter case they emit. */
inline bool sameHexDigest(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) return false;
    for (std::size_t index = 0; index < left.size(); ++index) {
        if (std::tolower(static_cast<unsigned char>(left[index])) !=
            std::tolower(static_cast<unsigned char>(right[index])))
            return false;
    }
    return true;
}

}  // namespace kiki::native::download_detail
