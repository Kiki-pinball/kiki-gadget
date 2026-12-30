#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ImportPlanDetail.h"

#include "core/Json.h"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace fs = std::filesystem;

namespace kiki::native::importplan::detail {
namespace {

std::wstring lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(), towlower);
    return value;
}

bool readSmall(const std::wstring &path, std::string *bytes) {
    std::error_code failure;
    const auto size = fs::file_size(path, failure);
    if (failure || size > 128 * 1024) return false;
    std::ifstream input(fs::path(path), std::ios::binary);
    if (!input) return false;
    bytes->assign(std::istreambuf_iterator<char>(input), {});
    return input.good() || input.eof();
}

}  // namespace

std::wstring absolutePath(const std::wstring &path) {
    if (path.empty()) return path;
    // UNC paths (\\server\share) are already absolute; don't try to make them absolute again
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        return fs::path(path).lexically_normal().wstring();
    }
    std::error_code failure;
    fs::path result = fs::absolute(path, failure).lexically_normal();
    return failure ? path : result.wstring();
}

std::wstring resolvedPath(const std::wstring &path) {
    if (path.empty()) return path;
    // UNC paths (\\server\share) are already absolute; handle them directly
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        std::error_code failure;
        fs::path result = fs::weakly_canonical(fs::path(path), failure);
        return failure ? fs::path(path).lexically_normal().wstring() : result.wstring();
    }
    std::error_code failure;
    fs::path result = fs::weakly_canonical(fs::absolute(path, failure), failure);
    return failure ? absolutePath(path) : result.wstring();
}

bool entryExists(const std::wstring &path) {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool parentIsDirectory(const std::wstring &path) {
    fs::path parent = fs::path(path).parent_path();
    while (!parent.empty() && !entryExists(parent.wstring())) {
        const fs::path next = parent.parent_path();
        if (next == parent) break;
        parent = next;
    }
    std::error_code failure;
    return !parent.empty() && fs::is_directory(parent, failure);
}

bool inside(const std::wstring &root, const std::wstring &candidate) {
    const fs::path leftPath(resolvedPath(root));
    const fs::path rightPath(resolvedPath(candidate));
    auto left = leftPath.begin();
    auto right = rightPath.begin();
    for (; left != leftPath.end(); ++left, ++right)
        if (right == rightPath.end() ||
            lower(left->wstring()) != lower(right->wstring()))
            return false;
    return true;
}

void add(Report *report, std::string code, std::string status,
         std::string message, std::wstring path) {
    report->prerequisites.push_back(
        {code, status, message, std::move(path)});
    if (status == "blocked")
        report->issues.push_back(
            {std::move(code), std::move(message),
             report->prerequisites.back().path});
}

std::string crc32(std::uint32_t value) {
    std::ostringstream output;
    output << std::hex << std::nouppercase << std::setw(8)
           << std::setfill('0') << value;
    return output.str();
}

bool cacheMatches(const std::wstring &cache, const std::wstring &manifest,
                  const zip::ImageMember &identity) {
    std::error_code failure;
    if (!fs::is_regular_file(cache, failure) ||
        fs::file_size(cache, failure) != identity.size || failure)
        return false;
    std::string text;
    json::Value value;
    std::string parseError;
    if (!readSmall(manifest, &text) ||
        !json::parse(text, &value, &parseError) || !value.isObject() ||
        value.object().size() != 4)
        return false;
    const json::Value *schema = value.find("schema");
    const json::Value *member = value.find("member");
    const json::Value *size = value.find("size");
    const json::Value *crc = value.find("crc32");
    std::uint64_t parsedSize = 0;
    return schema && member && size && crc && schema->isNumber() &&
           schema->numberToken() == "1" && member->isString() &&
           member->string() == identity.name &&
           size->unsignedInteger(&parsedSize) && parsedSize == identity.size &&
           crc->isString() && crc->string() == crc32(identity.crc32);
}

}  // namespace kiki::native::importplan::detail
