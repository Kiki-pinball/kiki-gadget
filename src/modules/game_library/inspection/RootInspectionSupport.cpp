#include "platform/ImportFile.h"
#include "RootInspectionDetail.h"

#include "modules/game_import/package/Package.h"
#include <algorithm>
#include <cwctype>

namespace fs = std::filesystem;

namespace kiki::native::inspect {

std::wstring importProblem(const RootReport &report) {
    if (report.issues.empty())
        return L"Cannot identify a runnable game and version. Choose a complete game installation.";
    const auto &issue = report.issues.front();
    return wide(issue.message) + (issue.path.empty() ? L"" : L"\r\n" + wide(issue.path));
}

namespace detail {

std::wstring absolute(const std::wstring &path) {
#ifdef _WIN32
    return resolvedWindowsPath(path);
#else
    std::error_code failure;
    fs::path result = fs::weakly_canonical(fs::absolute(io::path(path), failure), failure);
    if (failure) result = fs::absolute(io::path(path), failure).lexically_normal();
    return io::name(result);
#endif
}

std::wstring lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t c) { return std::towlower(c); });
    return value;
}

bool inside(const fs::path &root, const fs::path &candidate) {
    std::error_code failure;
    const fs::path canonicalRoot = fs::weakly_canonical(root, failure);
    if (failure) return false;
    const fs::path canonicalCandidate = fs::weakly_canonical(candidate, failure);
    if (failure) return false;
    auto left = canonicalRoot.begin();
    auto right = canonicalCandidate.begin();
    for (; left != canonicalRoot.end(); ++left, ++right) {
        if (right == canonicalCandidate.end()) return false;
#ifdef _WIN32
        if (lower(left->wstring()) != lower(right->wstring())) return false;
#else
        if (*left != *right) return false;
#endif
    }
    return true;
}

std::string relativePath(const fs::path &root, const fs::path &path) {
    std::error_code failure;
    fs::path value = fs::relative(path, root, failure);
    if (failure) value = path.lexically_relative(root);
#ifdef _WIN32
    return utf8(value.generic_wstring());
#else
    return value.generic_string();
#endif
}

void issue(RootReport *report, std::string code, std::string message,
           std::string path) {
    report->issues.push_back(
        {std::move(code), "error", std::move(message), std::move(path)});
}

void issue(SysrootReport *report, std::string code, std::string message,
           std::string path) {
    report->issues.push_back(
        {std::move(code), "error", std::move(message), std::move(path)});
}

bool directoryInside(const fs::path &root, const fs::path &path) {
    std::error_code failure;
    return fs::is_directory(path, failure) && inside(root, path);
}

bool regularInside(const fs::path &root, const fs::path &path) {
    std::error_code failure;
    return fs::is_regular_file(path, failure) && inside(root, path);
}

bool reparsePoint(const fs::path &path) {
#ifdef _WIN32
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    std::error_code ec;
    return fs::is_symlink(path, ec);
#endif
}

bool emptyIdentity(const Identity &value) {
    return value.gameId.empty() && value.version.empty() &&
           value.titleDirectory.empty() && value.sidx.empty();
}

bool emptyRuntime(const Runtime &value) {
    return value.platform.empty() && value.guestAbi.empty() &&
           value.gameBinary.empty() && value.gameSha256.empty();
}

}  // namespace detail
}  // namespace kiki::native::inspect
