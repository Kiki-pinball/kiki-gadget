#pragma once
#include "DriveFolderListing.h"
#include <map>
#include <atomic>
#include <functional>
#include <future>
#include <mutex>

namespace kiki::native::drive_tables {
enum class TableStatus { Checking, Unknown, SignedOut, Available, Missing, Ambiguous };
struct TableAvailability {
    bool rootChecked = false;
    std::vector<DriveEntry> folders;
    std::map<std::wstring, TableStatus> folderStatus;
};
using FolderLookup = std::function<bool(const std::wstring &, std::vector<DriveEntry> *)>;
// Four bounded readers, one complete root listing. Failed folders remain unknown.
inline TableAvailability scanTableAvailability(const FolderLookup &list, const std::atomic<bool> &cancel,
        const std::function<void(const TableAvailability &)> &progress = {}) {
    TableAvailability result;
    std::vector<DriveEntry> entries;
    if (cancel || !list(std::wstring(kKikiRootFolderId), &entries) || cancel) return result;
    result.rootChecked = true;
    result.folders = gameFolders(entries);
    if (progress) progress(result);
    std::atomic<size_t> next{0};
    std::mutex mutex;
    std::vector<std::future<void>> workers;
    for (size_t worker = 0; worker < 4 && worker < result.folders.size(); ++worker)
        workers.push_back(std::async(std::launch::async, [&] {
            while (!cancel) {
                const auto index = next.fetch_add(1);
                if (index >= result.folders.size()) break;
                std::vector<DriveEntry> files;
                TableStatus status = TableStatus::Unknown;
                try {
                    if (list(result.folders[index].id, &files))
                        status = tableOffers(files).empty() ? TableStatus::Missing : TableStatus::Available;
                } catch (const std::exception &) { /* Preserve unknown on transport failure. */ }
                std::lock_guard<std::mutex> lock(mutex);
                result.folderStatus[result.folders[index].id] = status;
                if (progress) progress(result);
            }
        }));
    for (auto &worker : workers) worker.get();
    return result;
}

class TableAvailabilityCache {
public:
    bool read(const std::wstring &account, uint64_t now, TableAvailability *out) const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (account.empty() || account != account_ || now < time_ || now - time_ >= 300000 || !value_.rootChecked) return false;
        *out = value_; return true;
    }
    void write(const std::wstring &account, uint64_t now, const TableAvailability &value) {
        std::lock_guard<std::mutex> lock(mutex_);
        // Never cache a transient error or incomplete/cancelled scan as an absence.
        if (!value.rootChecked || value.folderStatus.size() != value.folders.size()) return;
        for (const auto &[id, status] : value.folderStatus) {
            (void)id;
            if (status == TableStatus::Unknown) return;
        }
        account_ = account; time_ = now; value_ = value;
    }
private:
    mutable std::mutex mutex_;
    std::wstring account_;
    uint64_t time_ = 0;
    TableAvailability value_;
};
inline TableStatus tableAvailability(const TableAvailability &inventory, const GameKey &game) {
    if (!inventory.rootChecked) return TableStatus::Unknown;
    int best = -1, score = 0;
    bool tied = false;
    for (size_t i = 0; i < inventory.folders.size(); ++i) {
        const int candidate = tableFolderMatchScore(inventory.folders[i].name, game);
        if (candidate > score) { best = static_cast<int>(i); score = candidate; tied = false; }
        else if (candidate && candidate == score) tied = true;
    }
    if (tied) return TableStatus::Ambiguous;
    if (best < 0) return TableStatus::Missing;
    const auto found = inventory.folderStatus.find(inventory.folders[best].id);
    return found == inventory.folderStatus.end() ? TableStatus::Unknown : found->second;
}
inline const wchar_t *tableStatusLabel(TableStatus status) {
    switch (status) {
        case TableStatus::Checking: return L"VPX table: checking Drive...";
        case TableStatus::Available: return L"VPX table available on Drive";
        case TableStatus::Missing: return L"No table shared with your account - ROM available";
        case TableStatus::Ambiguous: return L"VPX table: folder match needs checking";
        case TableStatus::SignedOut: return L"VPX table: sign in to Google Drive to check";
        default: return L"VPX table: could not check Drive - retry";
    }
}
} // namespace kiki::native::drive_tables
