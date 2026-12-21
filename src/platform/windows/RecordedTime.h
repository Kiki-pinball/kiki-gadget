#pragma once

#include "../../core/Json.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <optional>
#include <string>

namespace kiki::native {

inline std::optional<uint64_t> recordedTime(const json::Value &record, const char *key) {
    const auto *value=record.find(key);
    uint64_t seconds=0;
    // Missing, malformed, or out-of-range metadata must never hide a valid award/score.
    if(!value || !value->unsignedInteger(&seconds) || !seconds || seconds>253402300799ULL)
        return std::nullopt;
    return seconds;
}

inline std::wstring recordedTimeText(std::optional<uint64_t> seconds) {
    if(!seconds || !*seconds || *seconds>253402300799ULL)return {};
    ULARGE_INTEGER ticks{};ticks.QuadPart=(*seconds+11644473600ULL)*10000000ULL;
    FILETIME file{ticks.LowPart,ticks.HighPart};
    SYSTEMTIME utc{},local{};
    if(!FileTimeToSystemTime(&file,&utc) || !SystemTimeToTzSpecificLocalTime(nullptr,&utc,&local))return {};
    wchar_t date[128]{};
    if(!GetDateFormatEx(LOCALE_NAME_USER_DEFAULT,DATE_SHORTDATE,&local,nullptr,date,128,nullptr))return {};
    return date;
}

}  // namespace kiki::native
