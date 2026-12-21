#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

namespace kiki::lite::progress {
// Map actual work onto the part of the operation reserved for this phase.
// Unknown lengths stay at the phase boundary until a measurement arrives.
inline unsigned span(unsigned start, unsigned end, std::uint64_t done, std::uint64_t total) {
    if (!total || end<=start) return start;
    if (done>=total) return end;
    return start+std::min(end-start-1,static_cast<unsigned>((end-start)*static_cast<double>(done)/total));
}

inline std::wstring bytes(std::uint64_t done, std::uint64_t total) {
    const auto amount=std::max(done,total);
    const unsigned unit=amount>=(1u<<20) ? 1u<<20 : amount>=1024 ? 1024 : 1;
    const auto format=[unit](std::uint64_t n) {
        auto value=std::to_wstring(n/unit);
        if (unit>1) value+=L"."+std::to_wstring(n%unit*10/unit);
        return value;
    };
    auto value=format(done);
    if (total) value+=L" of "+format(total);
    return value+(unit==1 ? L" bytes" : unit==1024 ? L" KiB" : L" MiB");
}

inline std::wstring files(std::uint64_t count, std::uint64_t total, const std::wstring &detail={}) {
    if (!total) return detail;
    auto value=std::to_wstring(count)+L" of "+std::to_wstring(total)+(total==1 ? L" file" : L" files");
    if (!detail.empty()) value+=L"  \u00b7  "+detail;
    return value;
}
} // namespace kiki::lite::progress
