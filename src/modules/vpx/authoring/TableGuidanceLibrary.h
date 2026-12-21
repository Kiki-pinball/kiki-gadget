#pragma once
#include "TableGuidanceCatalog.h"
#include <cstdint>

namespace kiki::gadget::workshop {
inline constexpr size_t kMaximumLibraryBytes = 4 * 1024 * 1024;
struct Publication {
    unsigned version = 0;
    std::string publishedAt, publishedBy, changeSummary, bytes, digest;
    std::vector<Guidance> topics;
};
const Publication &bundledPublication();
bool decodePublication(const std::string &, Publication *, std::string *error);
bool canReplace(const Publication &current, const Publication &next, std::string *error);
}
