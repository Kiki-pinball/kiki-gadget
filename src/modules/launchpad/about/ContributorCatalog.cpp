#include "ContributorCatalog.h"

namespace kiki::native::about {

const std::vector<Repository> &repositories() {
    static const std::vector<Repository> projects{
        {L"kiki", L"https://github.com/Kiki-pinball/kiki"},
        // The engine sources now live in kiki. Keep one
        // entry per former project so its contributors stay credited.
        {L"kiki/runtime", L"https://github.com/Kiki-pinball/kiki/tree/main/runtime"},
        {L"kiki/systems/spike-common", L"https://github.com/Kiki-pinball/kiki/tree/main/systems/spike-common"},
        {L"kiki/systems/spike2", L"https://github.com/Kiki-pinball/kiki/tree/main/systems/spike2"},
        {L"kiki-vpx-plugin", L"https://github.com/Kiki-pinball/kiki-vpx-plugin"},
        {L"kiki-gadget", L"https://github.com/Kiki-pinball/kiki-gadget"},
        {L"dynarmic", L"https://github.com/Kiki-pinball/dynarmic"},
    };
    return projects;
}

}  // namespace kiki::native::about
