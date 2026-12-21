#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "TablePermissions.h"
#include "core/Json.h"
#include "core/SignedUpdateContract.h"
#include "platform/windows/PortableEnvironment.h"
#include <fstream>

namespace kiki::native::table_permissions {
namespace fs = std::filesystem;
namespace {

using Value = json::Value;
constexpr size_t maxBytes = 2 * 1024 * 1024;

bool validText(const std::wstring &text) {
    return text.find(L'\0') == text.npos && wide(utf8(text)) == text;
}

std::string encode(const std::string &key, const Checklist &list) {
    if (!validText(list.plan)) return {};
    Value::Array people;
    for (const auto &p : list.people) {
        if (!validText(p.name) || !validText(p.note)) return {};
        people.emplace_back(Value::Object{
            {"name", Value(utf8(p.name))}, {"credit", Value(json::Number{std::to_string(static_cast<int>(p.credit))})},
            {"approved", Value(p.approved)}, {"note", Value(utf8(p.note))}});
    }
    return json::encode(Value(Value::Object{
        {"schema", Value(json::Number{"1"})}, {"release", Value(key)},
        {"plan", Value(utf8(list.plan))}, {"people", Value(std::move(people))}}));
}

bool stringField(const Value &item, const char *name, std::wstring &out) {
    const auto *v = item.find(name);
    if (!v || !v->isString() || v->string().find('\0') != std::string::npos) return false;
    out = wide(v->string());
    return utf8(out) == v->string();
}

bool decode(const std::string &bytes, const std::string &key, Checklist &list) {
    Value root;
    if (!json::parse(bytes, &root, nullptr, maxBytes)) return false;
    const auto *schema = root.find("schema"), *release = root.find("release"), *people = root.find("people");
    if (!schema || !schema->isNumber() || schema->numberToken() != "1" ||
        !release || !release->isString() || release->string() != key ||
        !people || !people->isArray() || !stringField(root, "plan", list.plan)) return false;
    for (const auto &item : people->array()) {
        const auto *credit = item.find("credit"), *approved = item.find("approved");
        std::uint64_t source = 0;
        std::wstring name;
        if (!credit || !credit->unsignedInteger(&source) || source > static_cast<unsigned>(Credit::Table) ||
            !approved || !approved->isBoolean() ||
            !stringField(item, "name", name) || !list.add(name)) return false;
        auto &person = list.people.back();
        person.credit = static_cast<Credit>(source);
        person.approved = approved->boolean();
        if (!stringField(item, "note", person.note)) return false;
    }
    return true;
}

// Only a missing record represents a new checklist. A zero-byte file is a
// failed read, so a later click cannot silently erase a damaged record.
bool read(const fs::path &file, std::string &bytes) {
    bytes.clear();
    std::error_code ec;
    if (!fs::exists(file, ec)) return !ec;
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in || in.tellg() <= 0 || static_cast<uint64_t>(in.tellg()) > maxBytes) return false;
    bytes.resize(static_cast<size_t>(in.tellg()));
    in.seekg(0);
    return static_cast<bool>(in.read(bytes.data(), bytes.size()));
}

bool publish(const fs::path &file, const std::string &bytes) {
    const auto staging = file.wstring() + L".tmp-" + std::to_wstring(GetCurrentProcessId()) +
                         L"-" + std::to_wstring(GetTickCount64());
    const auto handle = CreateFileW(staging.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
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

} // namespace

bool Store::load(const fs::path &config, const Release &release, Checklist &list) {
    file_.clear();
    if (config.empty() || release.kind != vps_feedback::Kind::Table || release.fileId.empty() ||
        !validText(release.gameId) || !validText(release.fileId) || !validText(release.version)) return false;

    // Derive a filename only from a hash, never from an untrusted title or
    // catalog path. Encode the three fields separately to avoid delimiter collisions.
    const Value id(Value::Array{Value(utf8(release.gameId)), Value(utf8(release.fileId)),
                                Value(utf8(release.version))});
    if (!update::sha256Bytes(json::encode(id, 0), &key_)) return false;
    const auto file = config / L"table-permissions" / (key_ + ".json");
    Checklist result;
    if (!read(file, snapshot_) || (!snapshot_.empty() && !decode(snapshot_, key_, result))) return false;
    result.includeCredits(release);
    file_ = file;
    list = std::move(result);
    return true;
}

bool Store::save(const Checklist &list) {
    if (file_.empty()) return false;
    auto bytes = encode(key_, list);
    if (bytes.empty() || bytes.size() > maxBytes) return false;
    std::error_code ec;
    fs::create_directories(file_.parent_path(), ec);
    if (ec) return false;
    struct Lock {
        HANDLE handle;
        ~Lock() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
    } lock{CreateFileW((file_.wstring() + L".lock").c_str(), GENERIC_WRITE, 0, nullptr,
                       OPEN_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr)};
    std::string current;
    if (lock.handle == INVALID_HANDLE_VALUE || !read(file_, current) || current != snapshot_ ||
        !publish(file_, bytes)) return false;
    snapshot_ = std::move(bytes);
    return true;
}

} // namespace kiki::native::table_permissions
