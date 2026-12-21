#define NOMINMAX
#include "MediaCatalog.h"
#include "core/Json.h"
#include "core/SignedUpdateContract.h"
#include "platform/windows/CentralDataRoot.h"
#include "platform/windows/PortableEnvironment.h"
#include <algorithm>
#include <cwctype>
#include <fstream>

namespace kiki::native::backglass::media_installation {
namespace {
namespace fs = std::filesystem;
std::wstring normalizedPath(const std::wstring &path) {
    std::error_code error;
    auto absolute = fs::absolute(path, error);
    if (error) return {};
    auto result = absolute.lexically_normal().make_preferred().wstring();
    std::transform(result.begin(), result.end(), result.begin(), std::towlower);
    return result;
}
std::string field(const json::Value &object, const char *name) {
    const auto *value = object.find(name);
    return value && value->isString() ? value->string() : std::string();
}
bool failure(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
    return false;
}
}

Catalog &catalog() {
    static Catalog instance([] {
        const auto root = centralDataRoot();
        return root.empty() ? fs::path() : fs::path(root) / L"config" / L"installed-media";
    }());
    return instance;
}

fs::path Catalog::recordPath(const std::wstring &media) const {
    if (directory_.empty() || media.empty()) return {};
    const auto path = normalizedPath(media);
    std::string hash;
    if (path.empty() || !update::sha256Bytes(utf8(path), &hash)) return {};
    return directory_ / (hash + ".json");
}

bool Catalog::contains(const std::wstring &media) const {
    std::error_code error;
    return fs::is_regular_file(recordPath(media), error);
}

Source Catalog::read(const std::wstring &media) const {
    return readAs(media, media);
}

Source Catalog::readAs(const std::wstring &recorded, const std::wstring &actual) const {
    const auto path = recordPath(recorded);
    std::error_code error;
    if (path.empty() || fs::file_size(path, error) > 16384 || error) return {};
    std::ifstream input(path, std::ios::binary);
    std::string bytes(std::istreambuf_iterator<char>(input), {}), hash;
    json::Value document;
    if (!json::parse(bytes, &document) || field(document, "schema") != "1" ||
        field(document, "path") != utf8(normalizedPath(recorded)) ||
        !update::sha256File(actual, &hash) || field(document, "sha256") != hash) return {};
    return stableSource({wide(field(document, "asset")), wide(field(document, "catalog"))});
}

bool Catalog::copyIdentity(const std::wstring &source, const std::wstring &destination, std::wstring *error) const {
    if (!contains(source)) return true;
    return record(destination, readAs(source, destination), error);
}

bool Catalog::record(const std::wstring &media, const Source &source, std::wstring *error) const {
    const auto path = recordPath(media);
    if (path.empty()) return failure(error, L"Gadget's media data folder is unavailable.");
    std::string hash;
    if (!update::sha256File(media, &hash, error)) return false;
    const auto safe = stableSource(source);
    const auto bytes = json::encode(json::Value(json::Value::Object{
        {"schema", json::Value(std::string("1"))},
        {"path", json::Value(utf8(normalizedPath(media)))},
        {"sha256", json::Value(hash)},
        {"asset", json::Value(utf8(safe.download))},
        {"catalog", json::Value(utf8(safe.row))}}));
    std::error_code code;
    fs::create_directories(directory_, code);
    if (code) return failure(error, L"Cannot create Gadget's media data folder.");
    const auto temporary = fs::path(path.wstring() + L".tmp");
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output || !output.write(bytes.data(), bytes.size()) || !output.flush()) {
            output.close(); fs::remove(temporary, code);
            return failure(error, L"Cannot save Gadget's installed-media record.");
        }
    }
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const auto reason = windowsError(GetLastError());
        fs::remove(temporary, code);
        return failure(error, L"Cannot save Gadget's installed-media record: " + reason);
    }
    if (error) error->clear();
    return true;
}

bool Catalog::forget(const std::wstring &media, std::wstring *error) const {
    const auto path = recordPath(media);
    std::error_code code;
    if (!path.empty()) fs::remove(path, code);
    if (code) return failure(error, L"Cannot remove Gadget's installed-media record.");
    if (error) error->clear();
    return true;
}
} // namespace kiki::native::backglass::media_installation
