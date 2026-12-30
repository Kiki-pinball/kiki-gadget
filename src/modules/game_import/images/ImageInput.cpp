#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ImageInput.h"

#include "../../../core/Json.h"
#include "../../../platform/windows/PortableEnvironment.h"
#include "../archive/zip/Zip.h"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace fs = std::filesystem;

namespace kiki::native {
namespace {

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

bool zipPath(const std::wstring &path) {
    std::wstring extension = fs::path(path).extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(), towlower);
    return extension == L".zip";
}

bool exists(const std::wstring &path) {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::string crc(std::uint32_t value) {
    std::ostringstream output;
    output << std::hex << std::nouppercase << std::setw(8)
           << std::setfill('0') << value;
    return output.str();
}

std::string escape(std::string_view value) {
    std::string output;
    for (unsigned char c : value) {
        if (c == '\"' || c == '\\') output.push_back('\\');
        if (c >= 0x20) output.push_back(static_cast<char>(c));
    }
    return output;
}

std::wstring makeAbsolute(const std::wstring &path) {
    if (path.empty()) return path;
    // UNC paths (\\server\share) are already absolute; don't try to make them absolute again
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        return fs::path(path).lexically_normal().wstring();
    }
    std::error_code failure;
    fs::path result = fs::absolute(path, failure).lexically_normal();
    return failure ? path : result.wstring();
}

bool readSmall(const std::wstring &path, std::string *text) {
    std::error_code failure;
    const auto size = fs::file_size(path, failure);
    if (failure || size > 128 * 1024) return false;
    std::ifstream input(fs::path(path), std::ios::binary);
    text->assign(std::istreambuf_iterator<char>(input), {});
    return input.good() || input.eof();
}

bool cacheMatches(const std::wstring &cache, const std::wstring &manifest,
                  const zip::ImageMember &identity) {
    std::error_code failure;
    if (!fs::is_regular_file(cache, failure) ||
        fs::file_size(cache, failure) != identity.size || failure) return false;
    std::string text, parseError;
    json::Value value;
    if (!readSmall(manifest, &text) ||
        !json::parse(text, &value, &parseError) || !value.isObject() ||
        value.object().size() != 4) return false;
    const json::Value *schema = value.find("schema");
    const json::Value *member = value.find("member");
    const json::Value *size = value.find("size");
    const json::Value *crc32 = value.find("crc32");
    std::uint64_t parsedSize = 0;
    return schema && member && size && crc32 &&
        schema->isNumber() && schema->numberToken() == "1" &&
        member->isString() && member->string() == identity.name &&
        size->unsignedInteger(&parsedSize) && parsedSize == identity.size &&
        crc32->isString() && crc32->string() == crc(identity.crc32);
}

bool writeNew(const std::wstring &path, const std::string &text,
              std::wstring *error) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD written = 0;
    const bool ok = file != INVALID_HANDLE_VALUE && text.size() <= MAXDWORD &&
        WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written,
                  nullptr) && written == text.size() && FlushFileBuffers(file);
    const DWORD failure = ok ? ERROR_SUCCESS : GetLastError();
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    if (!ok) {
        DeleteFileW(path.c_str());
        setError(error, L"Cannot write raw-cache identity metadata: " +
                            windowsError(failure));
    }
    return ok;
}

bool safeTemporary(const fs::path &path, const fs::path &parent) {
    // For UNC paths, use path directly without trying to make it absolute
    if (!path.empty() && !parent.empty()) {
        const std::wstring pathStr = path.wstring();
        const std::wstring parentStr = parent.wstring();
        
        fs::path absPath, absParent;
        
        // Check if paths are UNC paths
        if (pathStr.size() >= 2 && pathStr[0] == L'\\' && pathStr[1] == L'\\') {
            absPath = fs::path(pathStr).lexically_normal();
        } else {
            absPath = fs::absolute(path).lexically_normal();
        }
        
        if (parentStr.size() >= 2 && parentStr[0] == L'\\' && parentStr[1] == L'\\') {
            absParent = fs::path(parentStr).lexically_normal();
        } else {
            absParent = fs::absolute(parent).lexically_normal();
        }
        
        return absPath.parent_path() == absParent &&
               path.filename().wstring().rfind(L"spike-extract-", 0) == 0;
    }
    return false;
}

}  // namespace

ImageInput::~ImageInput() {
    if (!temporaryPath_.empty() &&
        safeTemporary(temporaryPath_, temporaryDirectory_))
        DeleteFileW(temporaryPath_.c_str());
}

bool ImageInput::open(const std::wstring &source,
                      const std::wstring &rawCache,
                      const std::string &imageMember,
                      const std::wstring &temporaryDirectory,
                      std::wstring *error) {
    path_.clear();
    temporaryPath_.clear();
    temporaryDirectory_.clear();
    reusedCache_ = false;
    std::error_code failure;
    const std::wstring sourcePath = makeAbsolute(source);
    if (sourcePath == source && !fs::is_regular_file(sourcePath, failure)) {
        setError(error, L"The selected image source is not a regular file.");
        return false;
    }
    if (!fs::is_regular_file(sourcePath, failure)) {
        setError(error, L"The selected image source is not a regular file.");
        return false;
    }
    if (!zipPath(sourcePath)) {
        if (!rawCache.empty() || !imageMember.empty()) {
            setError(error, L"--raw-cache and --image-member apply only to ZIP archives.");
            return false;
        }
        path_ = sourcePath;
        return true;
    }

    std::vector<zip::ImageMember> members;
    if (!zip::inspectImageMembers(sourcePath, &members, error)) return false;
    std::vector<zip::ImageMember> selected;
    for (const auto &member : members)
        if (imageMember.empty() || member.name == imageMember)
            selected.push_back(member);
    if (selected.empty()) {
        setError(error, imageMember.empty()
            ? L"The ZIP archive has no eligible .raw or .iso member."
            : L"The requested ZIP image member is unavailable.");
        return false;
    }
    if (selected.size() != 1) {
        setError(error, imageMember.empty()
            ? L"The ZIP archive has multiple disk images; use --image-member."
            : L"The requested ZIP image member occurs more than once.");
        return false;
    }
    const zip::ImageMember identity = selected.front();
    if (!rawCache.empty()) {
        const std::wstring cache = makeAbsolute(rawCache);
        const std::wstring manifest = cache + L".spike-extract.json";
        const std::wstring partial = cache + L".partial";
        if (exists(partial)) {
            setError(error, L"An incomplete raw-cache artifact already exists: " + partial);
            return false;
        }
        if (cacheMatches(cache, manifest, identity)) {
            path_ = cache;
            reusedCache_ = true;
            return true;
        }
        if (exists(cache) || exists(manifest)) {
            setError(error, L"Existing raw-cache artifacts do not match this ZIP member.");
            return false;
        }
        if (!fs::is_directory(fs::path(cache).parent_path(), failure)) {
            setError(error, L"The raw-cache parent is not a directory.");
            return false;
        }
        zip::ExtractResult expanded;
        if (!zip::extractImageMember(sourcePath, identity.name, partial,
                                     &expanded, error)) return false;
        if (!MoveFileExW(partial.c_str(), cache.c_str(), MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(partial.c_str());
            setError(error, L"Cannot publish the verified raw cache: " +
                                windowsError(GetLastError()));
            return false;
        }
        const std::string metadata = "{\"crc32\":\"" + crc(identity.crc32) +
            "\",\"member\":\"" + escape(identity.name) +
            "\",\"schema\":1,\"size\":" + std::to_string(identity.size) +
            "}\n";
        const std::wstring manifestPartial = manifest + L".partial";
        if (!writeNew(manifestPartial, metadata, error) ||
            !MoveFileExW(manifestPartial.c_str(), manifest.c_str(),
                         MOVEFILE_WRITE_THROUGH)) {
            DeleteFileW(manifestPartial.c_str());
            DeleteFileW(cache.c_str());
            if (error && error->empty())
                *error = L"Cannot publish raw-cache identity metadata.";
            return false;
        }
        path_ = cache;
        return true;
    }

    if (!fs::is_directory(temporaryDirectory, failure)) {
        setError(error, L"The temporary raw-image directory is unavailable.");
        return false;
    }
    temporaryDirectory_ = makeAbsolute(temporaryDirectory);
    temporaryPath_ = (fs::path(temporaryDirectory_) /
        (L"spike-extract-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(GetTickCount64()) + L".raw")).wstring();
    if (!safeTemporary(temporaryPath_, temporaryDirectory_) || exists(temporaryPath_)) {
        setError(error, L"A safe temporary raw-image path could not be allocated.");
        temporaryPath_.clear();
        return false;
    }
    zip::ExtractResult expanded;
    if (!zip::extractImageMember(sourcePath, identity.name, temporaryPath_,
                                 &expanded, error)) {
        DeleteFileW(temporaryPath_.c_str());
        temporaryPath_.clear();
        return false;
    }
    path_ = temporaryPath_;
    return true;
}

}  // namespace kiki::native
