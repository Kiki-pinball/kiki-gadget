#include "RuntimeFailureGuidance.h"

#include <algorithm>
#include <cwctype>

namespace kiki::native::runtime_failure_guidance {

Category categorizeRuntimeStartFailure(const std::wstring &detail) {
    std::wstring normalized = detail;
    std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                   [](wchar_t value) { return std::towlower(value); });
    if (normalized.find(L"private egl/gles") != std::wstring::npos ||
        normalized.find(L"egl/gles display backend") != std::wstring::npos)
        return Category::HostGraphicsBackend;
    if (normalized.find(L"unsupported guest") != std::wstring::npos ||
        normalized.find(L"the selected machine or image format is unavailable") != std::wstring::npos)
        return Category::UnsupportedMachineProfile;
    if (normalized.find(L"missing guest runtime") != std::wstring::npos)
        return Category::IncompleteGuestExtraction;
    return Category::Other;
}

}  // namespace kiki::native::runtime_failure_guidance
