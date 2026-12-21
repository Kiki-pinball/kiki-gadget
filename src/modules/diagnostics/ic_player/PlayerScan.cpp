#include "PlayerScan.h"

#include <cctype>

namespace kiki::native::ic {
namespace {

bool isFraming(char value) {
    return value == ' ' || value == '\t' || value == '\r' || value == '\n' ||
           value == '\0';
}

bool equalsIgnoringCase(const std::string &left, const std::string &right) {
    if (left.size() != right.size()) return false;
    for (std::size_t index = 0; index < left.size(); ++index) {
        const auto first = static_cast<unsigned char>(left[index]);
        const auto second = static_cast<unsigned char>(right[index]);
        if (std::tolower(first) != std::tolower(second)) return false;
    }
    return true;
}

bool matchesPlayer(const Player &player, const std::string &scan) {
    const std::string code = player.text("code");
    if (!code.empty() && code == scan) return true;
    const std::string uuid = player.text("user_uuid");
    if (!uuid.empty() && equalsIgnoringCase(uuid, scan)) return true;
    const std::string alias = player.text("scan_code");
    return !alias.empty() && equalsIgnoringCase(alias, scan);
}

}  // namespace

std::string normalizeScan(std::string_view raw) {
    std::size_t begin = 0;
    std::size_t end = raw.size();
    while (begin < end && isFraming(raw[begin])) ++begin;
    while (end > begin && isFraming(raw[end - 1])) --end;
    return std::string(raw.substr(begin, end - begin));
}

std::vector<std::string> extractScans(std::string *buffer) {
    std::vector<std::string> scans;
    if (!buffer) return scans;
    std::size_t begin = 0;
    for (;;) {
        const std::size_t terminator = buffer->find_first_of("\r\n", begin);
        if (terminator == std::string::npos) break;
        std::string scan = normalizeScan(
            std::string_view(*buffer).substr(begin, terminator - begin));
        if (!scan.empty() && scan.size() <= kMaxScanLength)
            scans.push_back(std::move(scan));
        begin = terminator + 1;
    }
    buffer->erase(0, begin);
    if (buffer->size() > kMaxBufferedScanBytes) buffer->clear();
    return scans;
}

const Player *findPlayerForScan(const PlayerStore &store,
                                const std::string &scan) {
    const std::string normalized = normalizeScan(scan);
    if (normalized.empty() || normalized.size() > kMaxScanLength)
        return nullptr;
    const Player *match = nullptr;
    for (const Player &player : store.players()) {
        if (!matchesPlayer(player, normalized)) continue;
        if (match) return nullptr;
        match = &player;
    }
    return match;
}

}  // namespace kiki::native::ic
