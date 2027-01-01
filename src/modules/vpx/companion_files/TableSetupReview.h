#pragma once
#include "MachineTableDefaults.h"

namespace kiki::native::table_setup_review {
struct Choice {
    std::string title, globalValue, sourceValue;
    std::vector<machine_defaults::Entry> overrides;
    bool selected = false;
};
struct Review {
    std::vector<Choice> choices;
    size_t inherited = 0, advanced = 0;
};
// Source can be a saved profile or a newly imported view INI. Imports are opt-in.
bool build(const std::string &source, const std::string &global, bool selectSaved,
           Review *, std::wstring *error);
// Replace only reusable view preferences. Unselected/matching values are absent
// from the stored profile, so later global changes remain inherited.
bool compose(const std::string &profile, const Review &, std::string *, std::wstring *error);

// Preserve saved choices, including the old setup dialog's "don't ask again".
inline bool askForLayout(const std::wstring &status, bool automatic) {
    // Older explicit Ask choices cleared the status and disabled automatic layouts.
    return status == L"ask" || (status.empty() && !automatic);
}
}
