#include "EditionUpdate.h"

// The public editions update from the public sources only.
namespace kiki::edition_update {

bool available() { return false; }

std::vector<std::wstring> additionalRuntimes() { return {}; }

Offer check(const Setup &, const std::atomic<bool> &) { return {}; }

Applied apply(const Setup &, const Offer &, native::pipeline::GadgetUpdate &, const std::wstring &,
              const std::atomic<bool> &, const Progress &) {
    Applied applied;
    applied.message = L"This edition has no update source of its own.";
    return applied;
}

Interrupted interrupted(const Setup &) { return {}; }

SupportSource supportSource(const Setup &) { return {}; }

SupportResult installSupport(const Setup &, bool, const std::atomic<bool> &, const Progress &) {
    SupportResult result;
    result.error = L"This edition installs the public VPX support package.";
    return result;
}

SupportResult checkSupport(const Setup &, const std::atomic<bool> &) {
    SupportResult result;
    result.error = L"This edition installs the public VPX support package.";
    return result;
}

bool restartAllowed(const Setup &) { return true; }

bool acceptsPrepared(const Setup &, const fs::path &) { return true; }

}  // namespace kiki::edition_update
