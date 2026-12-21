#include "ContributorCatalog.h"

#include <iostream>
#include <set>

int main() {
    const auto &projects = kiki::native::about::repositories();
    if (kiki::native::about::repositoryRows() != 4) return 1;
    std::set<std::wstring> urls;
    for (const auto &project : projects) {
        urls.insert(project.url);
        // Consolidated engine projects are credited inside kiki, never in retired repositories.
        for (const wchar_t *retired : {L"/kiki-runtime", L"/kiki-spike-common", L"/kiki-spike2"})
            if (project.url.find(retired) != std::wstring::npos) return 1;
    }
    if (projects.size() != 7 || urls.size() != 7 ||
        !urls.count(L"https://github.com/Kiki-pinball/kiki") ||
        !urls.count(L"https://github.com/Kiki-pinball/kiki/tree/main/runtime") ||
        !urls.count(L"https://github.com/Kiki-pinball/kiki/tree/main/systems/spike-common") ||
        !urls.count(L"https://github.com/Kiki-pinball/kiki/tree/main/systems/spike2") ||
        !urls.count(L"https://github.com/Kiki-pinball/kiki-vpx-plugin") ||
        !urls.count(L"https://github.com/Kiki-pinball/kiki-gadget") ||
        !urls.count(L"https://github.com/Kiki-pinball/dynarmic")) return 1;
    return 0;
}
