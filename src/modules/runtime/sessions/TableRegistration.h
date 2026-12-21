#pragma once
#include <string>

namespace kiki::native::table_launch {

// Only an unregistered table continues through ordinary discovery. An invalid
// registration stops there; it never falls back to the table's own profile.
enum class Registration { Unregistered, Valid, Invalid };

inline Registration classify(bool registered, bool valid) {
    if (!registered) return Registration::Unregistered;
    return valid ? Registration::Valid : Registration::Invalid;
}

// Preparation continues only with the registration the launch began with:
// still absent, or still present with the same profile.
inline bool unchanged(bool expectedRegistered, const std::wstring &expectedProfile,
                      bool registered, const std::wstring &profile) {
    if (expectedRegistered != registered) return false;
    return !registered || expectedProfile == profile;
}

inline constexpr wchar_t kRegistrationChanged[] =
    L"The game's registration changed while it was being prepared. Nothing was started. Try again.";

}  // namespace kiki::native::table_launch
