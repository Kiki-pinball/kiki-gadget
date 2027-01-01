#pragma once
#include <string>
#include <map>
#include <vector>

namespace kiki::native::detail {
// Only these reviewed progression features may gate launch on save analysis.
// Other games keep their current saves without an interactive progress review.
bool requiresProgressReview(const std::wstring &profile);
struct SaveUpgradeOption {
    std::wstring path, version, summary;
    std::string fingerprint;
    std::map<std::string, std::string> records;
};
struct SaveUpgradeReview {
    std::wstring state, profile;
    std::vector<SaveUpgradeOption> options; // Nonempty progress sources in descending version order.
    std::string destinationFingerprint;
    bool combineRecords = false; // Internal automatic plan, never a picker choice.
    std::wstring notice;
    std::vector<SaveUpgradeOption> comparedSaves; // Includes empty and ancestral copies.
};
bool inspectSaveUpgrade(const std::wstring &state, const std::wstring &profile,
                        SaveUpgradeReview *review, std::wstring *error);
bool inspectLaunchSaveUpgrade(const std::wstring &state, const std::wstring &profile,
                              SaveUpgradeReview *review, std::wstring *error);
bool applySaveUpgradeChoice(const SaveUpgradeReview &review, size_t selected,
                           std::wstring *error);
bool recoverSaveUpgrade(const std::wstring &state, std::wstring *error);
} // namespace kiki::native::detail
