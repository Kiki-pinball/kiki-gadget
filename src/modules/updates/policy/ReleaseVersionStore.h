#pragma once

#include <string>

namespace kiki::native::update_policy {

// The downgrade-protection high-water mark persists beside the other
// portable gadget settings in the KikiData config INI (kiki.ini) under
// [updates] highest_accepted_release_version.
std::wstring loadHighestAcceptedReleaseVersion(const std::wstring &configFile);

// Raises the persisted mark to acceptedVersion when raisesHighWaterMark
// agrees; the mark is never lowered. Returns true when the mark was raised
// and saved; false when it already covers acceptedVersion or the write
// failed (error then receives the reason).
bool recordAcceptedReleaseVersion(const std::wstring &configFile,
                                  const std::wstring &acceptedVersion,
                                  std::wstring *error = nullptr);

}  // namespace kiki::native::update_policy
