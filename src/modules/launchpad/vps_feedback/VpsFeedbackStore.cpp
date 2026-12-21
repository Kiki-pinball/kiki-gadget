#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "VpsFeedback.h"
#include "core/Json.h"
#include "platform/windows/PortableEnvironment.h"
#include <algorithm>
#include <fstream>

namespace kiki::native::vps_feedback {
namespace fs = std::filesystem;
namespace {
using V = json::Value;
constexpr unsigned retiredKind = 3;
constexpr size_t limit = 16 * 1024 * 1024;
constexpr wchar_t filename[] = L"vps-feedback.json";

V number(unsigned n) { return V(json::Number{std::to_string(n)}); }
V text(const std::wstring &s) { return V(utf8(s)); }

std::string encode(const Library &library, V::Array items) {
    for (const auto &entry : library.entries) {
        const auto &r = entry.release;
        V::Array authors, originals, files;
        for (const auto &author : r.authors) authors.push_back(text(author));
        for (const auto &author : r.parentAuthors) originals.push_back(text(author));
        for (const auto &file : entry.attached)
            files.emplace_back(V::Object{{"table", text(file.table)}, {"file", text(file.file)},
                                         {"revision", text(file.revision)}});
        items.emplace_back(V::Object{
            {"kind", number(static_cast<unsigned>(r.kind))}, {"gameId", text(r.gameId)},
            {"fileId", text(r.fileId)}, {"title", text(r.title)}, {"version", text(r.version)},
            {"authors", V(std::move(authors))}, {"page", text(r.page.url)}, {"thumbnail", text(r.thumbnail)},
            {"parentAuthors", V(std::move(originals))},
            {"mode", number(static_cast<unsigned>(entry.mode))}, {"plays", number(entry.plays)},
            {"next", number(entry.next)}, {"attached", V(std::move(files))}});
    }
    return json::encode(V(V::Object{{"schema", number(1)}, {"items", V(std::move(items))}}));
}

bool string(const V &item, const char *field, std::wstring &value) {
    const auto *v = item.find(field);
    if (!v || !v->isString() || v->string().find('\0') != std::string::npos) return false;
    value = wide(v->string());
    return utf8(value) == v->string();
}

bool integer(const V &item, const char *field, unsigned max, unsigned &out) {
    const auto *v = item.find(field);
    std::uint64_t number = 0;
    if (!v || !v->unsignedInteger(&number) || number > max) return false;
    out = static_cast<unsigned>(number);
    return true;
}

bool decodeEntry(const V &v, Entry &entry) {
    auto &r = entry.release;
    unsigned kind = 0, mode = 0;
    std::wstring page;
    if (!integer(v, "kind", static_cast<unsigned>(Kind::Rom), kind) ||
        !integer(v, "mode", static_cast<unsigned>(Mode::Off), mode) ||
        !integer(v, "plays", 1'000'000'000, entry.plays) ||
        !integer(v, "next", 1'000'000'000 + interval, entry.next) || !entry.next ||
        !string(v, "gameId", r.gameId) || !string(v, "fileId", r.fileId) || r.fileId.empty() ||
        !string(v, "title", r.title) || r.title.empty() || !string(v, "version", r.version) ||
        !string(v, "thumbnail", r.thumbnail) || !string(v, "page", page)) return false;
    r.page = communityPage(page);
    if (r.page.url != page || (!r.thumbnail.empty() &&
        (r.thumbnail.rfind(backglass::kVpsSpreadsheetUrl, 0) != 0 ||
         r.thumbnail.find_first_of(L"?#") != r.thumbnail.npos))) return false;
    r.kind = static_cast<Kind>(kind);
    entry.mode = static_cast<Mode>(mode);
    const auto *authors = v.find("authors"), *files = v.find("attached");
    if (!authors || !authors->isArray() || !files || !files->isArray()) return false;
    for (const auto &a : authors->array()) {
        if (!a.isString() || a.string().find('\0') != std::string::npos) return false;
        r.authors.push_back(wide(a.string()));
    }
    if (const auto *parents = v.find("parentAuthors")) {
        if (!parents->isArray()) return false;
        for (const auto &a : parents->array()) {
            if (!a.isString() || a.string().find('\0') != std::string::npos) return false;
            r.parentAuthors.push_back(wide(a.string()));
        }
    }
    for (const auto &f : files->array()) {
        Attachment file;
        if (!string(f, "table", file.table) || !string(f, "file", file.file) ||
            !string(f, "revision", file.revision)) return false;
        if (kind != retiredKind && (file.table.empty() || file.file.empty() || file.revision.empty())) return false;
        entry.attached.push_back(std::move(file));
    }
    return true;
}

bool replace(const fs::path &file, const std::string &bytes) {
    if (bytes.empty() || bytes.size() > limit) return false;
    const auto staging = file.wstring() + L".tmp-" + std::to_wstring(GetCurrentProcessId()) +
                         L"-" + std::to_wstring(GetTickCount64());
    const auto handle = CreateFileW(staging.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(handle, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
                    written == bytes.size() && FlushFileBuffers(handle);
    CloseHandle(handle);
    if (ok && MoveFileExW(staging.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(staging.c_str());
    return false;
}

bool load(const fs::path &config, Library &library, V::Array *retired) {
    if (config.empty()) return false;
    const auto path = config / filename;
    std::error_code error;
    if (!fs::exists(path, error)) {
        if (error) return false;
        library = {};
        return true;
    }
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream || stream.tellg() <= 0 || static_cast<std::uint64_t>(stream.tellg()) > limit) return false;
    std::string bytes(static_cast<size_t>(stream.tellg()), '\0');
    stream.seekg(0);
    V root;
    if (!stream.read(bytes.data(), bytes.size()) || !json::parse(bytes, &root, nullptr, limit)) return false;
    const auto *items = root.find("items");
    unsigned schema = 0;
    if (!integer(root, "schema", 1, schema) || schema != 1 || !items || !items->isArray()) return false;
    Library decoded;
    for (const auto &item : items->array()) {
        Entry entry;
        if (!decodeEntry(item, entry)) return false;
        // Preserve old records on disk without exposing them to the UI or play counter.
        if (static_cast<unsigned>(entry.release.kind) == retiredKind) {
            if (retired) retired->push_back(item);
            continue;
        }
        decoded.entries.push_back(std::move(entry));
    }
    library = std::move(decoded);
    return true;
}
} // namespace

bool read(const fs::path &config, Library &library) {
    return load(config, library, nullptr);
}

bool change(const fs::path &config, const std::function<bool(Library &)> &edit) {
    if (config.empty()) return false;
    std::error_code error;
    fs::create_directories(config, error);
    if (error) return false;
    // Serialize read/modify/write across open windows and Gadget instances.
    // A damaged or future-format library is never replaced by an empty one.
    struct Lock {
        HANDLE handle;
        ~Lock() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
    } lock{CreateFileW((config / L"vps-feedback.lock").c_str(), GENERIC_WRITE, 0, nullptr,
                       OPEN_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr)};
    Library library;
    V::Array retired;
    if (lock.handle == INVALID_HANDLE_VALUE || !load(config, library, &retired)) return false;
    return !edit(library) || replace(config / filename, encode(library, std::move(retired)));
}
} // namespace kiki::native::vps_feedback
