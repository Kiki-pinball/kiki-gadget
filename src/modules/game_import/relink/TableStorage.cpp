#include "TableStorage.h"
#include "StorageCopy.h"
#include "../../updates/installation/IniFileDetail.h"
#include "Relink.h"
#include "RelinkDetail.h"
#include "../../../platform/windows/StorageDirectory.h"

namespace fs = std::filesystem;
namespace kiki::native::table_storage {
namespace {
fs::path physical(const fs::path &path) {
    std::error_code error;
    const auto result = physicalStoragePath(path, error);
    if (error) throw fs::filesystem_error("Cannot resolve storage location", path, error);
    return result;
}
bool same(const fs::path &a, const fs::path &b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}
bool contains(const fs::path &parent, const fs::path &child) {
    size_t length = 0;
    return relink::detail::prefixMatch(child.wstring(), parent.wstring(), &length);
}
bool present(const fs::path &path) {
    if (GetFileAttributesW(extendedLengthPath(path.wstring()).c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    const auto code = GetLastError();
    if (code != ERROR_FILE_NOT_FOUND && code != ERROR_PATH_NOT_FOUND)
        throw path.wstring() + L"\r\n" + windowsError(code);
    return false;
}
void rename(const fs::path &from, const fs::path &to) {
    if (!MoveFileExW(extendedLengthPath(from.wstring()).c_str(), extendedLengthPath(to.wstring()).c_str(), MOVEFILE_WRITE_THROUGH))
        throw L"Could not move " + from.wstring() + L" to " + to.wstring() + L"\r\n" + windowsError(GetLastError());
}
}

// A fresh destination belongs exclusively to this operation. Keep the old
// tree until the destination has been published, compared, and connected.
// Never delete data through an existing user-created junction.
bool relocate(const fs::path &table, const wchar_t *kind, const fs::path &destination,
              bool existing, std::wstring *error, bool *unsupported) {
    if (unsupported) *unsupported = false;
    if (!error) return false;
    error->clear();
    fs::path stage, preparedLink, retired, slot, source, previousLink, target;
    bool ownStage = false, ownLink = false, detached = false, published = false, linkDetached = false;
    bool activeLink = false;
    try {
        if (!table.is_absolute() || (std::wstring_view(kind) != L"images" && std::wstring_view(kind) != L"states") ||
            !destination.is_absolute()) throw std::wstring(L"Choose an absolute storage folder.");
        fs::create_directories(table / L"kiki");
        const auto logical = (table / L"kiki" / kind).lexically_normal();
        slot = physical(table / L"kiki") / kind;
        source = slot;
        const auto ownerRecord = slot.wstring() + L".gadget-location";
        const bool returning = same(destination.lexically_normal(), slot) || same(destination.lexically_normal(), logical);
        target = returning ? slot : physical(destination);
        const bool hasSource = present(slot);
        if (hasSource) {
            const auto attributes = GetFileAttributesW(slot.c_str());
            if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                std::wstring current;
                if (!relink::junctionTarget(slot.wstring(), &current, error)) return false;
                if (!fs::is_directory(current)) throw L"The configured storage drive is unavailable:\r\n" + current;
                source = physical(current);
                if (same(source, target) || !existing) return true;
                std::string recorded;
                if (!maintenance::detail::readSmallFile(ownerRecord, &recorded, nullptr) ||
                    !same(wide(recorded), source))
                    throw L"This table links to a folder managed outside Gadget:\r\n" + current;
                previousLink = slot.wstring() + L".kiki-previous-link";
            }
            if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) throw L"A file occupies " + slot.wstring();
            if (!existing && !fs::is_empty(slot)) return true;
        }
        if (returning && same(slot, source)) return true;
        if ((!returning && (contains(slot, target) || contains(target, slot))) ||
            contains(source, target) || contains(target, source))
            throw std::wstring(L"Choose a folder outside the current storage tree.");
        retired = source.wstring() + L".kiki-before-move";
        if (present(retired) || (!previousLink.empty() && present(previousLink)))
            throw L"A previous move retained original files. Review them before continuing:\r\n" + retired.wstring();
        if (!returning && present(target)) throw L"The destination already exists. Choose a different parent to avoid merging game data:\r\n" + target.wstring();
        fs::create_directories(target.parent_path());
        stage = target.wstring() + L".kiki-moving";
        preparedLink = slot.wstring() + L".kiki-new-link";
        if (!CreateDirectoryW(extendedLengthPath(stage.wstring()).c_str(), nullptr))
            throw L"Could not create destination staging folder:\r\n" + stage.wstring() + L"\r\n" + windowsError(GetLastError());
        ownStage = true;
        if (!returning) {
            if (!relink::createJunction(target.wstring(), preparedLink.wstring(), error, unsupported)) throw *error;
            ownLink = true;
        }
        if (hasSource) copyTree(source, stage, target, logical);
        if (!previousLink.empty() && returning) {
            table_storage::rename(slot, previousLink);
            linkDetached = true;
        }
        table_storage::rename(stage, target);
        ownStage = false;
        published = true;
        if (!returning && !fs::equivalent(preparedLink, target))
            throw std::wstring(L"The table cannot access the new folder through its storage link.");
        if (hasSource) {
            table_storage::rename(source, retired);
            detached = true;
        }
        if (!previousLink.empty() && !returning) {
            table_storage::rename(slot, previousLink);
            linkDetached = true;
        }
        if (!returning) {
            table_storage::rename(preparedLink, slot);
            ownLink = false;
            activeLink = true;
        }
        // Keep the table connected during the byte comparison. The detached
        // original remains recoverable if Windows or Gadget stops here.
        if (hasSource) verifyTree(retired, target, source, logical);
        activeLink = false;
        published = false;
        detached = false;
        linkDetached = false;
        if (!previousLink.empty()) RemoveDirectoryW(previousLink.c_str());
        if (returning) DeleteFileW(ownerRecord.c_str());
        else if (!maintenance::detail::writeReplacement(ownerRecord, utf8(target.wstring()), error))
            throw *error + L"\r\nStorage is connected. Previous files were retained at " + retired.wstring();
        if (hasSource && !removeDirectoryTree(retired.wstring()))
            throw L"The new folder is connected. Windows retained part of the original here:\r\n" + retired.wstring();
        return true;
    } catch (const std::wstring &message) {
        *error = message;
    } catch (const fs::filesystem_error &ex) {
        *error = wide(ex.what());
    }
    if (activeLink && !RemoveDirectoryW(slot.c_str())) {
        *error += L"\r\nThe new location is still connected. Original files were retained at " + retired.wstring();
        return false;
    }
    if (detached && !MoveFileExW(retired.c_str(), source.c_str(), MOVEFILE_WRITE_THROUGH)) {
        *error += L"\r\nRestore the original folder from " + retired.wstring();
        published = false; // Keep the verified copy as well.
    }
    if (ownLink) RemoveDirectoryW(preparedLink.c_str());
    if (ownStage && !removeDirectoryTree(stage.wstring())) *error += L"\r\nStaging retained at " + stage.wstring();
    if (published && !removeDirectoryTree(target.wstring())) *error += L"\r\nCopy retained at " + target.wstring();
    if (linkDetached && !MoveFileExW(previousLink.c_str(), slot.c_str(), MOVEFILE_WRITE_THROUGH))
        *error += L"\r\nRestore the table link from " + previousLink.wstring();
    return false;
}
}
