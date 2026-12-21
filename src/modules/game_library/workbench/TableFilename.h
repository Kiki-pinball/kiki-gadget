#pragma once

#include <filesystem>
#include <fstream>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>

namespace kiki::native::workbench {

// A reversible rename, held open until the caller has saved the new selection.
// Files are moved on the same volume; VPX content and embedded version stay intact.
class TableFilenameChange {
public:
    TableFilenameChange() = default;
    TableFilenameChange(const TableFilenameChange &) = delete;
    TableFilenameChange &operator=(const TableFilenameChange &) = delete;
    ~TableFilenameChange() { if (!committed_) rollback(); }

    static std::filesystem::path destination(const std::filesystem::path &table) {
        return table.parent_path() / (table.parent_path().filename().wstring() + L".vpx");
    }

    void apply(const std::filesystem::path &table, bool allowDatedBackup) {
        namespace fs = std::filesystem;
        if (!moves_.empty() || committed_) throw std::runtime_error("Rename already used");
        const auto target = destination(table);
        if (_wcsicmp(table.extension().c_str(), L".vpx") || table.parent_path().filename().empty())
            throw std::runtime_error("Choose a VPX table inside a named game folder");
        requireFile(table);
        if (_wcsicmp(table.c_str(), target.c_str()) == 0) return;
        std::vector<std::pair<fs::path, fs::path>> planned{{table, target}};
        for (const auto *extension : {L".ini", L".directb2s", L".scv", L".nix", L".vbs", L".pov", L".res"}) {
            auto source = table; source.replace_extension(extension);
            auto dest = target; dest.replace_extension(extension);
            if (fs::exists(source)) { requireFile(source); planned.emplace_back(source, dest); }
        }
        const auto sourceRecord = fs::path(table.wstring() + L".original-name.txt");
        const auto targetRecord = fs::path(target.wstring() + L".original-name.txt");
        if (fs::exists(sourceRecord)) { requireFile(sourceRecord); planned.emplace_back(sourceRecord, targetRecord); }
        std::vector<fs::path> displaced;
        for (const auto &entry : planned)
            if (fs::exists(entry.second)) { requireFile(entry.second); displaced.push_back(entry.second); }
        if (fs::exists(targetRecord) && !fs::exists(sourceRecord)) {
            requireFile(targetRecord); displaced.push_back(targetRecord);
        }
        if (!displaced.empty()) {
            if (!allowDatedBackup) throw std::runtime_error("The folder name is already in use; choose dated backup to replace it");
            const auto parent = table.parent_path() / L"Previous versions";
            if (fs::exists(parent) && (GetFileAttributesW(parent.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT))
                throw std::runtime_error("Backup folder must not be a link");
            fs::create_directories(parent);
            SYSTEMTIME time{}; GetLocalTime(&time);
            wchar_t date[64]{};
            swprintf(date, 64, L"%04u-%02u-%02u %02u-%02u-%02u", time.wYear, time.wMonth,
                     time.wDay, time.wHour, time.wMinute, time.wSecond);
            for (unsigned suffix = 0; suffix < 10000; ++suffix) {
                backup_ = parent / (std::wstring(date) + (suffix ? L"-" + std::to_wstring(suffix) : L""));
                if (fs::create_directory(backup_)) break;
                backup_.clear();
            }
            if (backup_.empty()) throw std::runtime_error("Cannot reserve a dated backup folder");
            for (const auto &path : displaced) move(path, backup_ / path.filename());
        }
        for (const auto &entry : planned) move(entry.first, entry.second);
        if (!fs::exists(sourceRecord) && !fs::exists(targetRecord)) {
            // Exclusive creation avoids replacing another process's provenance record.
            const auto name = table.filename().u8string();
            const auto text = std::string(name.begin(), name.end()) + "\r\n";
            HANDLE file = CreateFileW(targetRecord.c_str(), GENERIC_WRITE, 0, nullptr,
                                      CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot save original table filename");
            createdRecord_ = targetRecord;
            DWORD written = 0;
            const bool ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) && written == text.size();
            CloseHandle(file);
            if (!ok) throw std::runtime_error("Cannot write original table filename");
        }
    }

    const std::filesystem::path &backup() const { return backup_; }
    void commit() { committed_ = true; }
    bool rollback() noexcept {
        namespace fs = std::filesystem;
        std::error_code error;
        if (!createdRecord_.empty()) {
            fs::remove(createdRecord_, error);
            if (error) return false;
            createdRecord_.clear();
        }
        while (!moves_.empty()) {
            const auto &entry = moves_.back();
            if (!MoveFileW(entry.second.c_str(), entry.first.c_str())) return false;
            moves_.pop_back();
        }
        if (!backup_.empty()) fs::remove(backup_, error);
        return true;
    }
private:
    static void requireFile(const std::filesystem::path &path) {
        const auto attributes = GetFileAttributesW(path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES ||
            attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
            throw std::runtime_error("Table and companion files must be regular files, not links");
    }
    void move(const std::filesystem::path &from, const std::filesystem::path &to) {
        moves_.emplace_back(from, to);
        if (!MoveFileW(from.c_str(), to.c_str())) {
            moves_.pop_back();
            throw std::runtime_error("Cannot rename a table file; close applications using it and check folder access");
        }
    }
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> moves_;
    std::filesystem::path backup_, createdRecord_;
    bool committed_ = false;
};

} // namespace kiki::native::workbench
