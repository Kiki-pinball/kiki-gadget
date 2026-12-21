/* Container sniffing and install-time validation for topper videos. The
 * Kiki VPX plugin's OpenH264 decoder plays only non-fragmented MP4/MOV with
 * an H.264 (avc1/avc3) track, so a download is checked here, before it is
 * placed beside a table, and refused with a plain explanation otherwise. */
#include "TopperInstall.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>

namespace kiki::native::backglass {
namespace {

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

bool startsWith(std::string_view bytes, std::string_view signature) {
    return bytes.substr(0, signature.size()) == signature;
}

bool looksLikeHtmlPage(std::string_view bytes) {
    std::string head(bytes.substr(0, 512));
    std::transform(head.begin(), head.end(), head.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    return head.find("<html") != std::string::npos ||
           head.find("<!doctype") != std::string::npos;
}

bool nameEndsWith(const std::wstring &name, const std::wstring &suffix) {
    if (name.size() < suffix.size()) return false;
    return std::equal(suffix.rbegin(), suffix.rend(), name.rbegin(),
                      [](wchar_t a, wchar_t b) {
                          return std::towlower(a) == std::towlower(b);
                      });
}

std::uint32_t be32(const unsigned char *bytes) {
    return (std::uint32_t(bytes[0]) << 24) | (std::uint32_t(bytes[1]) << 16) |
           (std::uint32_t(bytes[2]) << 8) | std::uint32_t(bytes[3]);
}

std::uint64_t be64(const unsigned char *bytes) {
    return (std::uint64_t(be32(bytes)) << 32) | be32(bytes + 4);
}

struct Box {
    std::uint64_t body = 0;
    std::uint64_t next = 0;
    char type[5] = {};
};

/* One box header at `offset`, bounded by `limit`: 32-bit size, size==1 with
 * a 64-bit largesize, or size==0 meaning to-the-end. False on truncation. */
bool readBox(std::ifstream &input, std::uint64_t offset, std::uint64_t limit,
             Box *box) {
    if (offset > limit || limit - offset < 8) return false;
    unsigned char header[8];
    input.clear();
    input.seekg(static_cast<std::streamoff>(offset));
    if (!input.read(reinterpret_cast<char *>(header), 8)) return false;
    std::uint64_t size = be32(header);
    std::memcpy(box->type, header + 4, 4);
    std::uint64_t headerSize = 8;
    if (size == 1) {
        unsigned char large[8];
        if (!input.read(reinterpret_cast<char *>(large), 8)) return false;
        size = be64(large);
        headerSize = 16;
    } else if (size == 0) {
        size = limit - offset;
    }
    if (size < headerSize || size > limit - offset) return false;
    box->body = offset + headerSize;
    box->next = offset + size;
    return true;
}

struct Tracks {
    bool avc = false;
    std::wstring codec;
};

// Check codec entries, not composition timing. The plugin reads ctts offsets
// and its shipped decoder handles the existing H.264 topper videos; timing
// offsets are not evidence that a video needs conversion.
void inspectTracks(std::ifstream &input, std::uint64_t offset,
                   std::uint64_t limit, bool sampleEntries, int depth, Tracks &tracks) {
    if (depth > 8) return;
    Box box;
    while (offset < limit) {
        if (!readBox(input, offset, limit, &box)) return;
        const std::string type(box.type);
        if (sampleEntries) {
            if (type == "avc1" || type == "avc3") tracks.avc = true;
            else if (type == "mp4v") tracks.codec = L"MPEG-4 Part 2 (mp4v)";
            else if (type == "hvc1" || type == "hev1") tracks.codec = L"HEVC / H.265";
            else if (type == "av01") tracks.codec = L"AV1";
            else if (type == "vp09") tracks.codec = L"VP9";
        } else if (type == "stsd" && box.next - box.body >= 8) {
            inspectTracks(input, box.body + 8, box.next, true, depth + 1, tracks);
        } else if (type == "trak" || type == "mdia" || type == "minf" || type == "stbl") {
            inspectTracks(input, box.body, box.next, false, depth + 1, tracks);
        }
        offset = box.next;
    }
}

}  // namespace

std::wstring topperDownloadExtension(std::string_view leadingBytes,
                                     const std::wstring &serverFileName,
                                     std::wstring *error) {
    if (error) error->clear();
    if (startsWith(leadingBytes, "\x89PNG\r\n\x1A\n")) return L"png";
    if (startsWith(leadingBytes, "\xFF\xD8\xFF")) return L"jpg";
    if (leadingBytes.size() >= 12 && startsWith(leadingBytes, "RIFF") &&
        leadingBytes.substr(8, 4) == "WEBP") return L"webp";
    if (leadingBytes.size() >= 8 && leadingBytes.substr(4, 4) == "ftyp")
        return L"mp4";
    if (looksLikeHtmlPage(leadingBytes)) {
        setError(error, L"The download was a web page, not topper media. Open the "
                        L"download page in a browser and fetch the image or video "
                        L"file itself.");
        return {};
    }
    if (startsWith(leadingBytes, "\x1A\x45\xDF\xA3"))
        return nameEndsWith(serverFileName, L".webm") ? L"webm" : L"mkv";
    if (leadingBytes.size() >= 12 && startsWith(leadingBytes, "RIFF") && leadingBytes.substr(8, 4) == "AVI ")
        return L"avi";
    if (startsWith(leadingBytes, "PK\x03\x04") ||
        startsWith(leadingBytes, "PK\x05\x06") ||
        startsWith(leadingBytes, "Rar!\x1A") ||
        startsWith(leadingBytes, "7z\xBC\xAF\x27\x1C")) {
        setError(error, L"The download is an archive. The topper player accepts "
                        L"PNG, JPG, WebP images or MP4 (H.264) videos; extract it "
                        L"and install the image or video inside it.");
        return {};
    }
    /* No recognizable signature: trust a video file name and let the full
     * validation decide; anything else is not worth saving. */
    if (nameEndsWith(serverFileName, L".mp4") ||
        nameEndsWith(serverFileName, L".m4v") ||
        nameEndsWith(serverFileName, L".mov"))
        return L"mp4";
    for (const auto *extension : {L"wmv", L"avi", L"mkv", L"webm"})
        if (nameEndsWith(serverFileName, std::wstring(L".") + extension)) return extension;
    setError(error, L"The download does not look like topper media; the topper "
                    L"player needs PNG, JPG, WebP or an H.264 MP4.");
    return {};
}

bool validateTopperMp4(const std::wstring &path, std::wstring *error) {
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    if (!input) {
        setError(error, L"Cannot open the topper video: " + path);
        return false;
    }
    input.seekg(0, std::ios::end);
    const std::streamoff end = input.tellg();
    if (end < 16) {
        setError(error, L"The file is too small to be an MP4 video.");
        return false;
    }
    const std::uint64_t size = static_cast<std::uint64_t>(end);
    bool sawMoov = false;
    Tracks tracks;
    Box box;
    for (std::uint64_t offset = 0; offset < size; offset = box.next) {
        if (!readBox(input, offset, size, &box)) {
            setError(error, L"The MP4 is malformed or truncated.");
            return false;
        }
        if (std::strcmp(box.type, "moof") == 0) {
            setError(error, L"Fragmented MP4 is not supported; re-export the "
                            L"topper video as a normal MP4.");
            return false;
        }
        if (std::strcmp(box.type, "moov") == 0) {
            sawMoov = true;
            inspectTracks(input, box.body, box.next, false, 0, tracks);
        }
    }
    if (!sawMoov) {
        setError(error, L"The file is not a complete MP4 video (it has no "
                        L"movie box).");
        return false;
    }
    if (!tracks.avc) {
        setError(error, tracks.codec.empty()
            ? L"This MP4 has no supported H.264 video track. MP4 is the file container; the topper player also needs H.264 video inside it."
            : L"This MP4 contains " + tracks.codec + L" video. MP4 is the file container; the topper player needs H.264 video inside it.");
        return false;
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::backglass
