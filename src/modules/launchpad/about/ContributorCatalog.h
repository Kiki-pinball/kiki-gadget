#pragma once

#include <string>
#include <vector>

namespace kiki::native::about {

inline constexpr int columns = 2;
inline constexpr wchar_t dedication[] = L"Bootsie & Salem";
inline constexpr wchar_t memory[] = L"For Bootsie & Salem.";
inline constexpr wchar_t installedTitle[] = L"What is installed";
inline constexpr wchar_t projectsTitle[] = L"Repositories";

struct Repository {
    std::wstring name;
    std::wstring url;
};
const std::vector<Repository> &repositories();

inline int repositoryRows() {
    return (static_cast<int>(repositories().size()) + columns - 1) / columns;
}

}  // namespace kiki::native::about
