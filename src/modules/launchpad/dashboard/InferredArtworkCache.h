#pragma once

#include <map>
#include <string>

/* The card artwork inferred from an extracted game root is found by walking
 * the root's assets, which costs a good part of a second per game. The
 * answer only changes when the root changes, so it is kept across runs in a
 * small text file: one line per root, "<root>\t<artwork>", where an empty
 * artwork records that the walk found nothing. */
namespace kiki::launchpad::dashboard::inferred_artwork_cache {

using Cache = std::map<std::wstring, std::wstring>;  // key: folded root path

// Reads the file into `cache`; a missing or unreadable file is an empty
// cache, never an error. Entries whose artwork no longer exists are dropped
// so a deleted file triggers a fresh walk.
void load(const std::wstring &path, Cache *cache);

// Writes the whole cache; failures are silent, the walk simply repeats.
void save(const std::wstring &path, const Cache &cache);

}  // namespace kiki::launchpad::dashboard::inferred_artwork_cache
