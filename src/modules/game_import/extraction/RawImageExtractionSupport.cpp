#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RawImageExtraction.h"
#include "RawImageExtractionDetail.h"

#include "../filesystem/ext/Ext.h"
#include "../filesystem/fat/Fat.h"
#include "../images/Image.h"
#include "../../../platform/windows/PortableEnvironment.h"
#include "../archive/zip/Zip.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cwctype>
#include <filesystem>
#include <memory>
#include <vector>

namespace fs = std::filesystem;

namespace kiki::native::extract {
namespace detail {

namespace {

std::wstring nativePath(const fs::path &path) {
    return extendedLengthPath(path.wstring());
}

bool createDirectory(const fs::path &path, std::wstring *error) {
    const std::wstring native = nativePath(path);
    if (CreateDirectoryW(native.c_str(), nullptr)) return true;
    const DWORD failure = GetLastError();
    if (failure == ERROR_ALREADY_EXISTS) {
        const DWORD attributes = GetFileAttributesW(native.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES &&
            (attributes & FILE_ATTRIBUTE_DIRECTORY))
            return true;
    }
    setError(error, extractionIoError(L"Creating extracted directory", {}, path, failure));
    return false;
}

// A link marker remains until its entire copy succeeds. On retry, completed
// files must match; incomplete files are never published at the final name.
bool copyLinkFile(const fs::path &source, const fs::path &destination,
                  const fs::path &scratch, std::wstring *error) {
    if (GetFileAttributesW(nativePath(destination).c_str()) != INVALID_FILE_ATTRIBUTES) {
        HANDLE left = CreateFileW(nativePath(source).c_str(), GENERIC_READ,
            FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        HANDLE right = CreateFileW(nativePath(destination).c_str(), GENERIC_READ,
            FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        bool equal = left != INVALID_HANDLE_VALUE && right != INVALID_HANDLE_VALUE;
        DWORD code = equal ? ERROR_SUCCESS : GetLastError();
        std::array<char, 65536> a{}, b{};
        while (equal) {
            DWORD na = 0, nb = 0;
            if (!ReadFile(left, a.data(), a.size(), &na, nullptr) ||
                !ReadFile(right, b.data(), b.size(), &nb, nullptr)) {
                code = GetLastError();
                equal = false;
                break;
            }
            if (na != nb || !std::equal(a.begin(), a.begin() + na, b.begin())) {
                code = ERROR_FILE_EXISTS;
                equal = false;
            }
            if (!na) break;
        }
        if (left != INVALID_HANDLE_VALUE) CloseHandle(left);
        if (right != INVALID_HANDLE_VALUE) CloseHandle(right);
        if (equal) return true;
        setError(error, extractionIoError(L"Resuming extracted link copy", source, destination, code));
        return false;
    }
    static std::atomic<unsigned> serial{0};
    if (!createDirectory(scratch, error)) return false;
    const fs::path temporary = scratch /
        (L".kiki-link-copy-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(++serial));
    if (!CopyFileW(nativePath(source).c_str(), nativePath(temporary).c_str(), TRUE)) {
        const DWORD code = GetLastError();
        if (code != ERROR_FILE_EXISTS && code != ERROR_ALREADY_EXISTS)
            DeleteFileW(nativePath(temporary).c_str());
        setError(error, extractionIoError(L"Copying extracted link", source, destination, code));
        return false;
    }
    const bool moved = moveExtractedEntry(temporary, destination, error);
    if (!moved) DeleteFileW(nativePath(temporary).c_str());
    return moved;
}

bool copyDirectory(const fs::path &source, const fs::path &destination,
                   const fs::path &scratch, std::wstring *error,
                   const std::function<bool(const fs::path &)> &progress) {
    if (!createDirectory(destination, error)) return false;
    const std::wstring search = nativePath(source / L"*");
    WIN32_FIND_DATAW entry{};
    HANDLE found = FindFirstFileW(search.c_str(), &entry);
    if (found == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) return true;
        setError(error, extractionIoError(L"Scanning extracted link source", source, {}, GetLastError()));
        return false;
    }
    bool ok = true;
    do {
        const std::wstring_view name(entry.cFileName);
        if (name == L"." || name == L"..") continue;
        const fs::path sourceEntry = source / entry.cFileName;
        const fs::path destinationEntry = destination / entry.cFileName;
        if (progress && !progress(sourceEntry)) {
            setError(error, L"Extraction was cancelled.");
            ok = false;
            break;
        }
        if ((entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            !(entry.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            if (!copyDirectory(sourceEntry, destinationEntry, scratch, error, progress)) {
                ok = false;
                break;
            }
        } else if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!createDirectory(destinationEntry, error)) {
                ok = false;
                break;
            }
        } else if (!copyLinkFile(sourceEntry, destinationEntry, scratch, error)) {
            ok = false;
            break;
        }
    } while (FindNextFileW(found, &entry));
    if (ok) {
        const DWORD failure = GetLastError();
        if (failure != ERROR_NO_MORE_FILES) {
            setError(error, extractionIoError(L"Scanning extracted link source", source, {}, failure));
            ok = false;
        }
    }
    FindClose(found);
    return ok;
}

// Lists a directory's entry names with explicit Win32 traversal. MinGW's
// std::filesystem directory iteration cannot open a directory past MAX_PATH
// even through the extended-length prefix, and silently returns the wrong
// listing instead of failing.
bool listEntries(const fs::path &directory, std::vector<fs::path> *entries,
                 std::wstring *error) {
    WIN32_FIND_DATAW entry{};
    HANDLE found = FindFirstFileW(nativePath(directory / L"*").c_str(), &entry);
    if (found == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) return true;
        setError(error, extractionIoError(L"Scanning extracted directory", directory, {}, GetLastError()));
        return false;
    }
    do {
        const std::wstring_view name(entry.cFileName);
        if (name == L"." || name == L"..") continue;
        entries->push_back(directory / entry.cFileName);
    } while (FindNextFileW(found, &entry));
    const DWORD completion = GetLastError();
    FindClose(found);
    if (completion != ERROR_NO_MORE_FILES) {
        setError(error, extractionIoError(L"Scanning extracted directory", directory, {}, completion));
        return false;
    }
    return true;
}

bool collectMarkers(const fs::path &directory, std::vector<fs::path> *markers,
                    std::wstring *error) {
    constexpr std::wstring_view suffix = L".kiki-symlink";
    std::vector<fs::path> entries;
    if (!listEntries(directory, &entries, error)) return false;
    for (const fs::path &entry : entries) {
        const DWORD attributes = GetFileAttributesW(nativePath(entry).c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) continue;
        if (attributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
                !collectMarkers(entry, markers, error))
                return false;
            continue;
        }
        const std::wstring name = entry.filename().wstring();
        if (name.size() > suffix.size() &&
            name.compare(name.size() - suffix.size(), suffix.size(),
                         suffix.data(), suffix.size()) == 0)
            markers->push_back(entry);
    }
    return true;
}

}  // namespace

std::wstring extractionIoError(const std::wstring &operation,
                               const fs::path &source,
                               const fs::path &destination, std::uint32_t code) {
    std::wstring message = operation + L" failed.\r\nWindows error " +
        std::to_wstring(code) + L": " + windowsError(code);
    if (!source.empty()) message += L"\r\nSource: " + source.wstring();
    if (!destination.empty()) message += L"\r\nDestination: " + destination.wstring();
    switch (code) {
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
        message += L"\r\nClose the program holding these files, or wait for it to finish, then retry.";
        break;
    case ERROR_ACCESS_DENIED:
        message += L"\r\nCheck folder permissions and whether another program is using these files, then retry.";
        break;
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL:
        message += L"\r\nFree space on the destination drive, then retry.";
        break;
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:
        message += L"\r\nA destination entry already exists. Resolve that conflict before retrying; it has not been overwritten.";
        break;
    default:
        message += L"\r\nResolve the reported filesystem problem before retrying.";
    }
    return message;
}

bool moveExtractedEntry(const fs::path &source, const fs::path &destination,
                        std::wstring *error) {
    // Brief directory locks have been observed during local extraction and
    // artwork installation. Retry only those errors, for at most two seconds.
    DWORD code = ERROR_SUCCESS;
    for (unsigned attempt = 0; attempt <= 40; ++attempt) {
        if (MoveFileExW(nativePath(source).c_str(), nativePath(destination).c_str(),
                        MOVEFILE_WRITE_THROUGH)) return true;
        code = GetLastError();
        if ((code != ERROR_ACCESS_DENIED && code != ERROR_SHARING_VIOLATION &&
             code != ERROR_LOCK_VIOLATION) || attempt == 40) break;
        Sleep(50);
    }
    setError(error, extractionIoError(L"Moving extracted files", source,
                                       destination, code));
    return false;
}

bool safeTemporary(const fs::path &temporary, const fs::path &parent) {
    const fs::path absoluteTemporary(absoluteWindowsPath(temporary.native()));
    const fs::path absoluteParent(absoluteWindowsPath(parent.native()));
    return !absoluteParent.empty() &&
        (absoluteParent / absoluteTemporary.filename()).native() == absoluteTemporary.native() &&
        absoluteTemporary.filename().native().rfind(L".kiki-extract-", 0) == 0;
}

void removeTemporary(const fs::path &temporary, const fs::path &parent) {
    if (!safeTemporary(temporary, parent)) return;
    removeDirectoryTree(temporary.wstring());
}

class TemporaryFile {
public:
    TemporaryFile(fs::path path, fs::path parent)
        : path_(std::move(path)), parent_(std::move(parent)) {}
    ~TemporaryFile() {
        if (safeTemporary(path_, parent_)) DeleteFileW(path_.c_str());
    }
private:
    fs::path path_;
    fs::path parent_;
};

bool moveChildren(const fs::path &source, const fs::path &destination,
                  std::wstring *error) {
    std::error_code failure;
    fs::create_directories(fs::path(nativePath(destination)), failure);
    if (failure) {
        setError(error, L"Cannot create the merged games directory: " +
                            wide(failure.message()));
        return false;
    }
    std::vector<fs::path> entries;
    if (!listEntries(source, &entries, error)) return false;
    for (const fs::path &entry : entries) {
        const fs::path target = destination / entry.filename();
        if (GetFileAttributesW(nativePath(target).c_str()) != INVALID_FILE_ATTRIBUTES) {
            setError(error, extractionIoError(L"Merging game partition entry " +
                entry.filename().wstring(), entry, target, ERROR_ALREADY_EXISTS));
            return false;
        }
        if (!moveExtractedEntry(entry, target, error)) return false;
    }
    return true;
}

bool markerTarget(const fs::path &root, const fs::path &marker,
                  fs::path *intended, fs::path *source,
                  std::wstring *error) {
    HANDLE input = CreateFileW(nativePath(marker).c_str(), GENERIC_READ,
                               FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    LARGE_INTEGER size{};
    if (input == INVALID_HANDLE_VALUE || !GetFileSizeEx(input, &size)) {
        const DWORD code = GetLastError();
        if (input != INVALID_HANDLE_VALUE) CloseHandle(input);
        setError(error, extractionIoError(L"Opening extracted link marker", marker, {}, code));
        return false;
    }
    if (size.QuadPart <= 0 || size.QuadPart > 4096) {
        CloseHandle(input);
        setError(error, L"An extracted symlink has an invalid target.");
        return false;
    }
    std::string encoded(static_cast<std::size_t>(size.QuadPart), '\0');
    DWORD bytesRead = 0;
    const bool read = ReadFile(input, encoded.data(),
                               static_cast<DWORD>(encoded.size()),
                               &bytesRead, nullptr);
    const DWORD code = read ? ERROR_HANDLE_EOF : GetLastError();
    CloseHandle(input);
    if (!read || bytesRead != encoded.size()) {
        setError(error, extractionIoError(L"Reading extracted link target", marker, {}, code));
        return false;
    }
    std::wstring target = wide(encoded);
    if (target.empty() || target.find(L'\0') != std::wstring::npos) {
        setError(error, L"An extracted symlink target is not valid UTF-8.");
        return false;
    }
    std::replace(target.begin(), target.end(), L'/', L'\\');
    *intended = marker;
    constexpr std::wstring_view suffix = L".kiki-symlink";
    std::wstring name = intended->filename().wstring();
    if (name.size() <= suffix.size() ||
        name.compare(name.size() - suffix.size(), suffix.size(), suffix.data(),
                     suffix.size()) != 0)
        return false;
    name.resize(name.size() - suffix.size());
    *intended = intended->parent_path() / name;
    if (!target.empty() && target.front() == L'\\') {
        while (!target.empty() && target.front() == L'\\') target.erase(0, 1);
        *source = absoluteWindowsPath((root / target).native());
    } else {
        *source = absoluteWindowsPath((intended->parent_path() / target).native());
    }
    const fs::path relative = source->lexically_relative(root);
    if (relative.empty() || *relative.begin() == L"..") {
        setError(error, L"An extracted guest symlink escapes the staged root.");
        return false;
    }
    return true;
}

bool finalizeLinks(
    const fs::path &stagedRoot, std::wstring *error,
    const std::function<bool(const fs::path &)> &progress) {
    // The normalized root keeps the path algebra in markerTarget valid for
    // markers found anywhere in the tree, including past MAX_PATH.
    const fs::path root(absoluteWindowsPath(displayPath(stagedRoot.native())));
    if (root.empty()) {
        setError(error, L"Cannot resolve the extraction staging directory.");
        return false;
    }
    const fs::path scratch = root.parent_path() / L"link-copies";
    for (unsigned pass = 0; pass < 32; ++pass) {
        std::vector<fs::path> markers;
        if (!collectMarkers(root, &markers, error)) return false;
        if (markers.empty()) return true;
        bool progressed = false;
        for (const fs::path &marker : markers) {
            if (progress && !progress(marker)) {
                setError(error, L"Extraction was cancelled.");
                return false;
            }
            fs::path intended, source;
            if (!markerTarget(root, marker, &intended, &source, error))
                return false;
            const DWORD sourceAttributes =
                GetFileAttributesW(nativePath(source).c_str());
            if (sourceAttributes != INVALID_FILE_ATTRIBUTES &&
                !(sourceAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                if (!copyLinkFile(source, intended, scratch, error)) return false;
            } else if (sourceAttributes != INVALID_FILE_ATTRIBUTES) {
                if (!copyDirectory(source, intended, scratch, error, progress))
                    return false;
            } else {
                continue;
            }
            if (!DeleteFileW(nativePath(marker).c_str())) {
                setError(error, extractionIoError(L"Removing resolved link marker", marker, {}, GetLastError()));
                return false;
            }
            progressed = true;
        }
        if (!progressed) {
            for (const fs::path &marker : markers) {
                fs::path intended, source;
                if (!markerTarget(root, marker, &intended, &source, error))
                    return false;
                if (!moveExtractedEntry(marker, intended, error)) {
                    return false;
                }
            }
            return true;
        }
    }
    setError(error, L"The extracted symlink graph is too deep.");
    return false;
}

bool ensureStateDirectory(const fs::path &root, const fs::path &relative,
                          std::wstring *error) {
    fs::path current = root;
    for (const fs::path &component : relative) {
        current /= component;
        if (!CreateDirectoryW(nativePath(current).c_str(), nullptr) &&
            GetLastError() != ERROR_ALREADY_EXISTS) {
            setError(error, extractionIoError(L"Creating game state directory", {}, current, GetLastError()));
            return false;
        }
    }
    if (directoryExists(nativePath(root / relative))) return true;
    setError(error, L"The required mutable namespace is not a directory: " +
                        relative.wstring());
    return false;
}

}  // namespace detail

}  // namespace kiki::native::extract
