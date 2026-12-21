#pragma once

#include "IcPlayerStore.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::ic {

/* The runtime's QR payload capacity (KIKI_QR_SCAN_PAYLOAD_CAPACITY). Longer
 * text could never be queued, so it is dropped whole rather than shortened:
 * a truncated login code is a different code, not a shorter one. */
inline constexpr std::size_t kMaxScanLength = 255;

/* An unterminated tail past this is noise or a reader configured without a
 * terminator, not a scan still arriving. */
inline constexpr std::size_t kMaxBufferedScanBytes = 4096;

/* Removes the framing a reader puts around scanned text. */
std::string normalizeScan(std::string_view raw);

/* Splits accumulated reader bytes into completed scans. A scan ends at CR or
 * LF, and the unterminated tail stays in `buffer`, so a scan split across two
 * reads still arrives whole. Partial text can never log the wrong player in:
 * resolution below requires an exact match against a known identity. */
std::vector<std::string> extractScans(std::string *buffer);

/* Resolves scanned text to the player it logs in. A scan matches that
 * player's nine-digit login code, their canonical UUID, or the `scan_code`
 * alias, which lets a QR the user already carries stand for a local player
 * without becoming their login code. Hexadecimal identities compare without
 * case. Two players answering to one scan match nothing: which of them is at
 * the machine is not something a scan can decide. */
const Player *findPlayerForScan(const PlayerStore &store,
                                const std::string &scan);

}  // namespace kiki::native::ic
