// Gadget release versions: the grammar, the Semantic Versioning order and the
// downgrade guard built on them.
#include "ReleaseVersion.h"
#include "ReleaseVersionGuard.h"
#include "modules/updates/availability/UpdateAvailability.h"

#include <cstdio>
#include <string>

namespace {
int failures = 0;

void check(bool ok, const std::wstring &what) {
    if (ok) return;
    std::fwprintf(stderr, L"FAIL: %ls\n", what.c_str());
    ++failures;
}
}  // namespace

int main() {
    using namespace kiki::native::update_policy;
    namespace available = kiki::native::update_availability;

    for (const wchar_t *valid : {L"0", L"0.294", L"0.293.0.0", L"1.0.0", L"1.0.0-alpha1",
                                 L"1.0.0-alpha.1", L"1.0.0-0", L"1.0.0-0a", L"1.0.0-x-y.--",
                                 L"1.0.0-rc.10", L"01.002", L"9999999999999999999.0", L"1.0.0--"})
        check(validReleaseVersion(std::wstring_view(valid)), std::wstring(L"valid ") + valid);
    for (const wchar_t *invalid : {L"", L".", L"1.", L".1", L"1..0", L"v1.0", L"1.0.0-",
                                   L"1.0.0-alpha.", L"1.0.0-alpha..1", L"1.0.0-.alpha",
                                   L"1.0.0-01", L"1.0.0-alpha.007", L"1.0.0+build",
                                   L"1.0.0-alpha+build", L"1.0.0-al_pha", L"1.0.0-\u00e9",
                                   L"1.0.0 ", L" 1.0.0", L"1-", L"-alpha",
                                   L"development", L"12345678901234567890.0"})
        check(!validReleaseVersion(std::wstring_view(invalid)), std::wstring(L"invalid ") + invalid);
    check(validReleaseVersion(std::string_view("1.0.0-alpha1")), L"narrow valid");
    check(!validReleaseVersion(std::string_view("1.0.0-alph\xc3\xa4")), L"narrow non-ASCII");
    check(!validReleaseVersion(std::string_view("1.0\0", 4)), L"embedded NUL");

    const wchar_t *ordered[] = {L"0.293", L"0.294", L"1.0.0-2", L"1.0.0-10", L"1.0.0-a",
                                L"1.0.0-alpha", L"1.0.0-alpha.1", L"1.0.0-alpha.beta",
                                L"1.0.0-alpha1", L"1.0.0-alpha10", L"1.0.0-alpha2",
                                L"1.0.0-alpha7", L"1.0.0-alpha8", L"1.0.0-alpha9",
                                L"1.0.0-alpha9.1", L"1.0.0-alpha9.2", L"1.0.0-alpha9.3", L"1.0.0-alpha9.10",
                                L"1.0.0-beta.1", L"1.0.0-beta.9",
                                L"1.0.0-beta.10", L"1.0.0-beta1",
                                L"1.0.0-rc1", L"1.0.0", L"1.0.1-alpha1", L"1.0.1", L"1.10"};
    const size_t count = sizeof ordered / sizeof *ordered;
    for (size_t left = 0; left < count; ++left)
        for (size_t right = 0; right < count; ++right) {
            const VersionOrder expected = left < right ? VersionOrder::Lower
                : left > right ? VersionOrder::Higher : VersionOrder::Equal;
            check(compareReleaseVersions(std::wstring_view(ordered[left]), ordered[right]) == expected,
                  std::wstring(ordered[left]) + L" vs " + ordered[right]);
        }
    check(compareReleaseVersions(L"1.0", L"1.0.0") == VersionOrder::Equal, L"missing segments are zero");
    check(compareReleaseVersions(L"1.0-rc.1", L"1.0.0-rc.1") == VersionOrder::Equal,
          L"missing segments are zero with a pre-release");
    check(compareReleaseVersions(L"1.2", L"1.10") == VersionOrder::Lower, L"numeric core");
    check(compareReleaseVersions(L"1.0.0-alpha.10", L"1.0.0-alpha.9") == VersionOrder::Higher,
          L"numeric identifiers");
    check(compareReleaseVersions(L"1.0.0-99999999999999999999999", L"1.0.0-100000000000000000000000") ==
          VersionOrder::Lower, L"long numeric identifiers");
    check(compareReleaseVersions(L"1.0.0-B", L"1.0.0-a") == VersionOrder::Lower, L"ASCII order");
    check(compareReleaseVersions(std::string_view("1.0.0"), std::string_view("1.0.0-rc1")) ==
          VersionOrder::Higher, L"narrow order");
    for (const wchar_t *garbage : {L"", L"development", L"1.0.0+1", L"1.0.0-01"}) {
        check(compareReleaseVersions(garbage, L"1.0.0") == VersionOrder::Unknown,
              std::wstring(L"unknown left ") + garbage);
        check(compareReleaseVersions(L"0.1", garbage) == VersionOrder::Unknown,
              std::wstring(L"unknown right ") + garbage);
    }

    // Downgrade guard.
    check(classifyFeedReleaseVersion(L"1.0.0", L"1.0.0-rc1") == FeedDecision::Downgrade,
          L"a pre-release after its release is a downgrade");
    check(classifyFeedReleaseVersion(L"1.0.0-alpha2", L"1.0.0-alpha1") == FeedDecision::Downgrade,
          L"an earlier pre-release is a downgrade");
    check(classifyFeedReleaseVersion(L"1.0.0-alpha1", L"0.294") == FeedDecision::Downgrade,
          L"the old numbering is below the first pre-release");
    check(classifyFeedReleaseVersion(L"0.294", L"1.0.0-alpha1") == FeedDecision::Allowed,
          L"the first pre-release follows the old numbering");
    check(classifyFeedReleaseVersion(L"1.0.0-alpha1", L"1.0.0-alpha1") == FeedDecision::Allowed,
          L"the same release");
    check(classifyFeedReleaseVersion(L"", L"0.1") == FeedDecision::Allowed, L"first run");
    check(effectiveHighWaterMark(L"0.294", L"1.0.0-alpha1") == L"1.0.0-alpha1", L"own build raises the mark");
    check(effectiveHighWaterMark(L"1.0.0", L"1.0.0-rc1") == L"1.0.0", L"own pre-release keeps the mark");
    check(effectiveHighWaterMark(L"1.0.0-rc1", L"development") == L"1.0.0-rc1", L"development build");
    check(effectiveHighWaterMark(L"damaged+", L"1.0.0-alpha1") == L"1.0.0-alpha1", L"damaged mark");
    check(raisesHighWaterMark(L"1.0.0-alpha1", L"1.0.0-alpha2"), L"newer pre-release raises");
    check(raisesHighWaterMark(L"1.0.0-rc1", L"1.0.0"), L"release raises over its pre-release");
    check(!raisesHighWaterMark(L"1.0.0", L"1.0.0-rc1"), L"pre-release never lowers");
    check(raisesHighWaterMark(L"", L"1.0.0-alpha1"), L"first accepted pre-release");
    check(!raisesHighWaterMark(L"", L"1.0.0+build"), L"unparsable never raises");

    // Offers and requirements against the running Gadget.
    // Installed clients already compare these as SemVer. Changing the spelling
    // of alpha alone would strand them, including the minimum-version check.
    for (const auto *existing : {L"1.0.0-alpha7", L"1.0.0-alpha8", L"1.0.0-alpha9"}) {
        for (const auto *older : {L"1.0.0-alpha10", L"1.0.0-alpha.10"})
            check(classifyFeedReleaseVersion(existing, older) == FeedDecision::Downgrade,
                  L"an incompatible transition must not lower the accepted version");
        check(available::newerGadget(L"1.0.0-beta.1", existing) &&
              !available::newerGadget(existing, L"1.0.0-beta.1"),
              L"the next dotted series works in both directions");
    }
    check(available::newerGadget(L"1.0.0-alpha2", L"1.0.0-alpha1"), L"newer pre-release offered");
    check(available::newerGadget(L"1.0.0", L"1.0.0-alpha9.4.1") &&
          classifyFeedReleaseVersion(L"1.0.0-alpha9.4.1", L"1.0.0") == FeedDecision::Allowed &&
          classifyFeedReleaseVersion(L"1.0.0", L"1.0.0-alpha9.4.1") == FeedDecision::Downgrade,
          L"offer the stable release to the last alpha and guard against downgrade");
    check(available::newerGadget(L"1.0.0", L"1.0.0-rc1"), L"release offered over its pre-release");
    check(!available::newerGadget(L"1.0.0-rc1", L"1.0.0"), L"pre-release not offered over the release");
    check(!available::newerGadget(L"1.0.0", L"development"), L"development build is never offered updates");
    check(!available::newerGadget(L"v2.0", L"1.0"), L"no v prefix for Gadget versions");
    check(available::componentNeedsUpdate("kiki-gadget", "a", "b", L"1.0.0-alpha2", L"1.0.0-alpha1"),
          L"Gadget component update");
    check(!available::componentNeedsUpdate("kiki-gadget", "a", "b", L"1.0.0-alpha1", L"1.0.0-alpha1"),
          L"rebuild of the same Gadget version");
    check(available::newer(L"v1.10", L"1.9"), L"table versions keep their own parser");

    if (failures) return 1;
    std::printf("release versions ok\n");
    return 0;
}
