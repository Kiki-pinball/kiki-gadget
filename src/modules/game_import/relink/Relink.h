#pragma once

#include <cstdint>
#include <string>

namespace kiki::native::relink {

bool junctionTarget(const std::wstring &path, std::wstring *target,
                    std::wstring *error = nullptr);
bool createJunction(const std::wstring &target, const std::wstring &path,
                    std::wstring *error = nullptr, bool *unsupported = nullptr);
bool repair(const std::wstring &root, const std::wstring &oldRoot,
            const std::wstring &newRoot, std::uint64_t *count,
            std::wstring *error = nullptr);

}  // namespace kiki::native::relink
