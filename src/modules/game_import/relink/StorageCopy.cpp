#include "StorageCopy.h"
#include "Relink.h"
#include "RelinkDetail.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <map>
#include <fstream>
#include <array>
#include <algorithm>

namespace fs = std::filesystem;
namespace kiki::native::table_storage {
namespace {
using Entries = std::map<std::wstring, DWORD>;
fs::path native(const fs::path &p) { return extendedLengthPath(p.wstring()); }
void fail(const fs::path &p, const wchar_t *reason) {
    throw std::wstring(reason) + L"\r\n" + p.wstring();
}
Entries children(const fs::path &p) {
    WIN32_FIND_DATAW item{};
    HANDLE find = FindFirstFileW(native(p / L"*").c_str(), &item);
    if (find == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) return {};
        fail(p, L"Cannot list the storage folder.");
    }
    Entries result;
    do {
        const std::wstring name(item.cFileName);
        if (name != L"." && name != L"..")
            result.emplace(name, item.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
    } while (FindNextFileW(find, &item));
    const DWORD end = GetLastError();
    FindClose(find);
    if (end != ERROR_NO_MORE_FILES) fail(p, L"Could not finish listing the storage folder.");
    return result;
}
bool sensitivity(const fs::path &p, const bool *desired = nullptr) {
    HANDLE dir = CreateFileW(native(p).c_str(), desired ? FILE_WRITE_ATTRIBUTES : FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (dir == INVALID_HANDLE_VALUE) fail(p, L"Cannot inspect folder attributes.");
    FILE_CASE_SENSITIVE_INFO flags{};
    if (desired && *desired) flags.Flags = FILE_CS_FLAG_CASE_SENSITIVE_DIR;
    const bool ok = desired ? SetFileInformationByHandle(dir, FileCaseSensitiveInfo, &flags, sizeof flags)
                           : GetFileInformationByHandleEx(dir, FileCaseSensitiveInfo, &flags, sizeof flags);
    const DWORD error = GetLastError();
    CloseHandle(dir);
    if (!ok && !desired && (error == ERROR_INVALID_PARAMETER || error == ERROR_NOT_SUPPORTED ||
                           error == ERROR_INVALID_FUNCTION)) return false;
    if (!ok) fail(p, L"Windows could not preserve case sensitivity. Check this drive's permissions.");
    return (flags.Flags & FILE_CS_FLAG_CASE_SENSITIVE_DIR) != 0;
}
bool sameBytes(const fs::path &left, const fs::path &right) {
    std::ifstream a(native(left), std::ios::binary), b(native(right), std::ios::binary);
    std::array<char, 65536> x, y;
    if (!a || !b) return false;
    do {
        a.read(x.data(), x.size()); b.read(y.data(), y.size());
        if (a.bad() || b.bad() || a.gcount() != b.gcount() ||
            !std::equal(x.begin(), x.begin() + a.gcount(), y.begin())) return false;
    } while (!a.eof());
    return b.eof();
}
struct Transfer {
    fs::path original, destination, logical;
    bool verify;

    void visit(const fs::path &src, const fs::path &out) const {
        const bool sourceCase = sensitivity(src);
        if (sourceCase != sensitivity(out)) {
            if (verify) fail(out, L"Folder case sensitivity did not match the original.");
            sensitivity(out, &sourceCase);
        }
        const auto entries = children(src);
        if (verify && entries != children(out)) fail(src, L"Folder contents changed during the move.");
        for (const auto &[name, attributes] : entries) {
            const fs::path from = src / name, to = out / name;
            if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                std::wstring target, error;
                if (!(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
                    !relink::junctionTarget(from.wstring(), &target, &error))
                    fail(from, L"Cannot migrate this type of filesystem link.");
                if (!fs::path(target).is_absolute())
                    fail(from, L"Cannot migrate a volume mount or device link.");
                size_t matched = 0;
                if (relink::detail::prefixMatch(target, original.wstring(), &matched) ||
                    relink::detail::prefixMatch(target, logical.wstring(), &matched))
                    target = destination.wstring() + target.substr(matched);
                if (verify) {
                    std::wstring actual;
                    if (!relink::junctionTarget(to.wstring(), &actual, &error) || actual != target)
                        fail(to, L"Could not verify the copied junction.");
                } else if (!relink::createJunction(target, native(to).wstring(), &error)) throw error;
            } else if (attributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!verify && !CreateDirectoryW(native(to).c_str(), nullptr)) fail(to, L"Cannot create folder.");
                visit(from, to);
            } else if (verify) {
                if (!sameBytes(from, to)) fail(from, L"The copied file did not match the original.");
            } else if (!CopyFileW(native(from).c_str(), native(to).c_str(), TRUE)) {
                fail(from, (L"Could not copy file: " + windowsError(GetLastError())).c_str());
            }
        }
    }
};
}
void copyTree(const fs::path &source, const fs::path &stage, const fs::path &destination, const fs::path &logical) {
    Transfer{source, destination, logical, false}.visit(source, stage);
}
void verifyTree(const fs::path &source, const fs::path &destination, const fs::path &original, const fs::path &logical) {
    Transfer{original, destination, logical, true}.visit(source, destination);
}
}
