#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace kiki::native::relink::detail {

struct Junction {
    std::filesystem::path path;
    std::wstring target;
};

void setError(std::wstring *out, const std::wstring &message);
std::wstring stripPrefix(std::wstring value);
std::wstring absolute(const std::wstring &value);
std::wstring physicalOldSpelling(const std::wstring &oldRoot);
bool prefixMatch(const std::wstring &target, const std::wstring &prefix,
                 std::size_t *length);
bool scan(const std::filesystem::path &root,
          std::vector<Junction> *junctions, std::wstring *error);

}  // namespace kiki::native::relink::detail
