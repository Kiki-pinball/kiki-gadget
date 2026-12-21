#pragma once
#include "MediaInstallation.h"
#include <windows.h>
#include <memory>

namespace kiki::native::backglass {
struct State;
inline constexpr wchar_t conversionTitle[] = L"Converting topper video";
struct ConvertedTopper {
    std::wstring path, error;
    media_installation::Source source;
    bool ok = false;
    ~ConvertedTopper() { if (!path.empty()) DeleteFileW(path.c_str()); }
};
bool offerTopperConversion(State &state, const std::wstring &source, bool deleteSource,
                           const media_installation::Source &origin, const std::wstring &reason);
void topperConversionFinished(State &state, std::unique_ptr<ConvertedTopper> result);
void installPreparedTopper(State &state, const std::wstring &source, bool deleteSource,
                           const media_installation::Source &origin);
} // namespace kiki::native::backglass
