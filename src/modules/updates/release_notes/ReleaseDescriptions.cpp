#define WIN32_LEAN_AND_MEAN
#include "ReleaseDescriptions.h"

#include "../../../platform/windows/PortableEnvironment.h"
#include "../../../core/Json.h"

#include <windows.h>

namespace kiki::native::release_descriptions {
namespace {

constexpr unsigned kReleaseDescriptionsResourceId = 9201;

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

const char *key(Component component) {
    switch (component) {
        case Component::Gadget: return "gadget";
        case Component::Plugin: return "plugin";
        case Component::Runtime: return "runtime";
    }
    return "";
}

bool readBullets(const json::Value *value,
                 std::vector<std::wstring> *bullets) {
    if (!value || !value->isArray() || !bullets) return false;
    bullets->clear();
    for (const auto &item : value->array()) {
        if (!item.isString() || item.string().empty()) return false;
        bullets->push_back(wide(item.string()));
    }
    return !bullets->empty();
}

void appendBullets(std::wstring_view heading,
                   const std::vector<std::wstring> &bullets,
                   std::wstring *result) {
    if (bullets.empty()) return;
    if (!result->empty()) *result += L"\r\n\r\n";
    *result += heading;
    for (const auto &bullet : bullets) *result += L"\r\n  \u2022 " + bullet;
}

}  // namespace

bool parse(std::string_view text, Component component,
           Description *description, std::wstring *error) {
    if (!description) {
        setError(error, L"The release-description destination is missing.");
        return false;
    }
    *description = {};
    json::Value root;
    std::string parseError;
    if (!json::parse(text, &root, &parseError) || !root.isObject()) {
        setError(error, L"The local release descriptions are not valid JSON: " +
                            wide(parseError));
        return false;
    }
    const json::Value *entry = root.find(key(component));
    const json::Value *version = entry && entry->isObject()
        ? entry->find("version") : nullptr;
    if (!version || !version->isString() || version->string().empty() ||
        !readBullets(entry->find("plain"), &description->plain) ||
        !readBullets(entry->find("technical"), &description->technical)) {
        *description = {};
        setError(error,
                 L"The selected local release description is incomplete.");
        return false;
    }
    description->version = wide(version->string());
    if (error) error->clear();
    return true;
}

bool loadEmbedded(Component component, Description *description,
                  std::wstring *error) {
    const HMODULE module = GetModuleHandleW(nullptr);
    const HRSRC resource = FindResourceW(
        module, MAKEINTRESOURCEW(kReleaseDescriptionsResourceId),
        MAKEINTRESOURCEW(10));
    if (!resource) {
        setError(error, L"The embedded release descriptions are missing.");
        return false;
    }
    const HGLOBAL loaded = LoadResource(module, resource);
    const DWORD size = SizeofResource(module, resource);
    const void *bytes = loaded ? LockResource(loaded) : nullptr;
    if (!bytes || !size) {
        setError(error, L"The embedded release descriptions are unreadable.");
        return false;
    }
    return parse(std::string_view(static_cast<const char *>(bytes), size),
                 component, description, error);
}

std::wstring formatForPrompt(const Description &description,
                             std::wstring_view offeredVersion) {
    if (!offeredVersion.empty() &&
        _wcsicmp(description.version.c_str(),
                 std::wstring(offeredVersion).c_str()) != 0) {
        return L"Newest offered package: " + std::wstring(offeredVersion) +
               L"\r\n\r\nRelease notes for this exact package have not been added yet.";
    }
    std::wstring result = L"Version " + description.version;
    appendBullets(L"What changed", description.plain, &result);
    appendBullets(L"Technical details", description.technical, &result);
    return result;
}

}  // namespace kiki::native::release_descriptions
