#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "UpdateJournal.h"
#include "../sources/WindowsApplication.h"
#include "../../../platform/windows/CentralDataRoot.h"

#include "../../../core/Json.h"
#include "../../../core/SignedUpdateContract.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>

namespace fs = std::filesystem;

namespace kiki::native::update {
namespace {

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

bool hex64(const std::string &value) {
    return value.size() == 64 &&
        std::all_of(value.begin(), value.end(), [](unsigned char c) {
            return std::isxdigit(c) != 0;
        });
}

std::string expectedName(const std::string &component) {
    if (component == "kiki-runtime") return kiki::product::runtime;
    if (component == "vpx-plugin") return kiki::product::edition.plugin;
    if (component == "kiki-gadget") return kiki::product::edition.application;
    return {};
}

std::string escape(std::string_view value) {
    std::string output;
    for (unsigned char character : value) {
        switch (character) {
            case '"': output += "\\\""; break;
            case '\\': output += "\\\\"; break;
            case '\b': output += "\\b"; break;
            case '\f': output += "\\f"; break;
            case '\n': output += "\\n"; break;
            case '\r': output += "\\r"; break;
            case '\t': output += "\\t"; break;
            default:
                if (character < 0x20) {
                    static constexpr char digits[] = "0123456789abcdef";
                    output += "\\u00";
                    output.push_back(digits[character >> 4]);
                    output.push_back(digits[character & 15]);
                } else {
                    output.push_back(static_cast<char>(character));
                }
        }
    }
    return output;
}

fs::path absolute(const std::wstring &path) {
    std::error_code failure;
    return fs::absolute(path, failure).lexically_normal();
}

bool directChild(const fs::path &child, const fs::path &parent) {
    return !child.empty() && !parent.empty() && child.parent_path() == parent;
}

bool validate(UpdateJournal *journal, const std::wstring &journalPath,
              std::wstring *error) {
    const fs::path executable = absolute(journal->applicationExecutable);
    const fs::path application = executable.parent_path();
    const fs::path package = application.parent_path();
    const fs::path central = centralDataRoot();
    // Keep old pending journals recoverable, without importing portable data.
    const fs::path legacy = application / L"KikiData";
    const fs::path pending = absolute(journal->pendingDirectory);
    const fs::path backup = absolute(journal->backupDirectory);
    const fs::path plan = absolute(journalPath);
    const auto within = [&](const fs::path &data) {
        return !data.empty() && directChild(pending, data / L"updates") &&
            directChild(backup, data / L"backups");
    };
    if (!windows_app::applicationTarget(journal->applicationExecutable) ||
        (!within(central) && !within(legacy)) ||
        plan != pending / L"update.json" || journal->files.empty() ||
        journal->files.size() > 3) {
        setError(error, L"The gadget update journal layout is unsafe.");
        return false;
    }
    journal->applicationExecutable = executable.wstring();
    journal->pendingDirectory = pending.wstring();
    journal->backupDirectory = backup.wstring();
    if (journal->paired() || !journal->supportSha256.empty() || !journal->feedSha256.empty()) {
        const fs::path vpx(journal->vpxExecutable);
        if (!product::edition.publicUpdates || journal->files.size() != 1 ||
            journal->files.front().component != "kiki-gadget" ||
            !hex64(journal->supportSha256) || !hex64(journal->feedSha256) ||
            !vpx.is_absolute() || vpx != vpx.lexically_normal() ||
            _wcsicmp(vpx.filename().c_str(), L"VPinballX_BGFX64.exe") ||
            journal->vpxExecutable.find(L'\0') != std::wstring::npos) {
            setError(error, L"The saved VPX update is invalid.");
            return false;
        }
    }
    std::set<std::string> components;
    for (PreparedFile &file : journal->files) {
        const std::string expected = expectedName(file.component);
        if (expected.empty() || !components.insert(file.component).second ||
            file.name != wide(expected) || !hex64(file.installedSha256) ||
            !hex64(file.payloadSha256)) {
            setError(error, L"The gadget update journal file list is invalid.");
            return false;
        }
        file.source = (pending / file.name).wstring();
        const bool applicationFile = file.component == "kiki-gadget";
        fs::path target = file.target.empty()
            ? (applicationFile ? executable : package / file.name)
            : absolute(file.target);
        const bool runtimeFile = file.component == "kiki-runtime";
        if ((applicationFile && target != executable) ||
            (!applicationFile && !runtimeFile &&
             target.filename() != file.name) ||
            (runtimeFile &&
             _wcsicmp(target.extension().c_str(), L".dll") != 0)) {
            setError(error, L"The gadget update target is unsafe.");
            return false;
        }
        file.target = target.wstring();
    }
    return true;
}

bool writeBytes(const std::wstring &path, const std::string &bytes,
                std::wstring *error) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        setError(error, L"Cannot create update journal: " +
                            windowsError(GetLastError()));
        return false;
    }
    DWORD written = 0;
    const bool ok = bytes.size() <= MAXDWORD &&
        WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                  &written, nullptr) && written == bytes.size() &&
        FlushFileBuffers(file);
    const DWORD failure = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(path.c_str());
        setError(error, L"Cannot write update journal: " +
                            windowsError(failure));
    }
    return ok;
}

bool requiredString(const json::Value &object, std::string_view name,
                    std::string *value) {
    const json::Value *field = object.find(name);
    if (!field || !field->isString() || field->string().empty()) return false;
    *value = field->string();
    return true;
}

}  // namespace

bool preparedUpdateApplies(const std::wstring &journalPath,
                           const std::wstring &applicationExecutable,
                           std::wstring *error) {
    if (error) error->clear();
    UpdateJournal journal;
    if (!readUpdateJournal(journalPath, &journal, error)) return false;
    std::error_code failure;
    if (!fs::equivalent(fs::path(applicationExecutable),
                        fs::path(journal.applicationExecutable), failure) || failure) {
        setError(error, L"The saved update belongs to another Gadget installation.");
        return false;
    }
    if (journal.paired()) {
        const fs::path pending(journal.pendingDirectory);
        std::string digest;
        if (!sha256File((pending / supportArchive).wstring(), &digest, error) ||
            digest != journal.supportSha256 ||
            !sha256File((pending / supportEnvelope).wstring(), &digest, error) ||
            digest != journal.feedSha256) {
            setError(error, L"The saved VPX package or signed release feed has changed.");
            return false;
        }
    }
    for (const PreparedFile &file : journal.files) {
        std::string installed;
        if (!sha256File(file.target, &installed, error)) return false;
        if (installed == file.payloadSha256 || installed != file.installedSha256) {
            setError(error, L"The installation has changed since this update was prepared.");
            return false;
        }
        std::string staged;
        if (!sha256File(file.source, &staged, error)) return false;
        if (staged != file.payloadSha256) {
            setError(error, L"The saved update payload no longer matches its verified hash.");
            return false;
        }
    }
    return true;
}

bool writeUpdateJournal(const std::wstring &path,
                        const UpdateJournal &input, std::wstring *error) {
    UpdateJournal journal = input;
    if (!validate(&journal, path, error)) return false;
    std::string bytes = journal.paired() ? "{\"schema_version\":2,\"vpx_executable\":\"" +
        escape(utf8(journal.vpxExecutable)) + "\",\"support_sha256\":\"" +
        journal.supportSha256 + "\",\"feed_sha256\":\"" + journal.feedSha256 + "\""
        : "{\"schema_version\":1";
    bytes += ",\"application_executable\":\"" +
        escape(utf8(journal.applicationExecutable)) +
        "\",\"pending_directory\":\"" +
        escape(utf8(journal.pendingDirectory)) +
        "\",\"backup_directory\":\"" +
        escape(utf8(journal.backupDirectory)) + "\",\"files\":[";
    for (size_t index = 0; index < journal.files.size(); ++index) {
        if (index) bytes += ',';
        const PreparedFile &file = journal.files[index];
        bytes += "{\"component\":\"" + escape(file.component) +
            "\",\"name\":\"" + escape(utf8(file.name)) +
            "\",\"target\":\"" + escape(utf8(file.target)) +
            "\",\"installed_sha256\":\"" + file.installedSha256 +
            "\",\"payload_sha256\":\"" + file.payloadSha256 + "\"}";
    }
    bytes += "]}";
    if (!writeBytes(path, bytes, error)) return false;
    if (error) error->clear();
    return true;
}

bool readUpdateJournal(const std::wstring &path, UpdateJournal *journal,
                       std::wstring *error) {
    if (!journal) return false;
    *journal = {};
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    LARGE_INTEGER size{};
    if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &size) ||
        size.QuadPart <= 0 || size.QuadPart > 128 * 1024) {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        setError(error, L"Cannot read the gadget update journal.");
        return false;
    }
    std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
    DWORD got = 0;
    const bool read = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                               &got, nullptr) && got == bytes.size();
    CloseHandle(file);
    json::Value root;
    std::string parseError;
    std::int64_t schema = 0;
    if (!read || !json::parse(bytes, &root, &parseError) || !root.isObject() ||
        !root.find("schema_version") ||
        !root.find("schema_version")->integer(&schema) || (schema != 1 && schema != 2)) {
        setError(error, L"The gadget update journal is invalid.");
        return false;
    }
    std::string executable, pending, backup;
    if (!requiredString(root, "application_executable", &executable) ||
        !requiredString(root, "pending_directory", &pending) ||
        !requiredString(root, "backup_directory", &backup)) {
        setError(error, L"The gadget update journal paths are invalid.");
        return false;
    }
    journal->applicationExecutable = wide(executable);
    journal->pendingDirectory = wide(pending);
    journal->backupDirectory = wide(backup);
    if (schema == 2) {
        std::string vpx;
        if (!requiredString(root, "vpx_executable", &vpx) ||
            !requiredString(root, "support_sha256", &journal->supportSha256) ||
            !requiredString(root, "feed_sha256", &journal->feedSha256)) {
            setError(error, L"The saved update is missing its VPX package.");
            return false;
        }
        journal->vpxExecutable = wide(vpx);
    } else if (root.find("vpx_executable") || root.find("support_sha256") || root.find("feed_sha256")) {
        setError(error, L"The saved update has an invalid VPX package.");
        return false;
    }
    const json::Value *files = root.find("files");
    if (!files || !files->isArray()) {
        setError(error, L"The gadget update journal has no file list.");
        return false;
    }
    for (const json::Value &record : files->array()) {
        PreparedFile fileRecord;
        std::string name;
        std::string target;
        if (!record.isObject() ||
            !requiredString(record, "component", &fileRecord.component) ||
            !requiredString(record, "name", &name) ||
            !requiredString(record, "installed_sha256",
                            &fileRecord.installedSha256) ||
            !requiredString(record, "payload_sha256",
                            &fileRecord.payloadSha256)) {
            setError(error, L"A gadget update journal file is invalid.");
            return false;
        }
        fileRecord.name = wide(name);
        if (const json::Value *targetValue = record.find("target");
            targetValue && targetValue->isString())
            fileRecord.target = wide(targetValue->string());
        journal->files.push_back(std::move(fileRecord));
    }
    if (!validate(journal, path, error)) return false;
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::update
