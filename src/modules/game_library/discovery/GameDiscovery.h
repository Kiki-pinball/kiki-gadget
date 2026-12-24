#pragma once

#include "platform/windows/PortableEnvironment.h"
#include "modules/vpx/table_script/TableIntegration.h"

#include <string>
#include <atomic>
#include <vector>

namespace kiki::native {

namespace inspect {
struct RootReport;
}

struct DiscoveredGame {
    std::wstring label;
    std::wstring tableIni;
    LaunchSettings settings;
};

struct TableEntry {
    std::wstring title;
    std::wstring directory;
    std::vector<std::wstring> tableFiles;
    std::wstring tableIni;
    std::wstring profileId;
    std::vector<std::wstring> extractedRomRoots;
    bool standaloneExtractedRoot = false;
    table_script::Integration integration = table_script::Integration::Unknown;
    std::wstring integrationTable;
    std::wstring integrationDetail;
    table_script::PinMameRom pinMameRom;
};

std::vector<std::wstring> installedRomRoots(const std::wstring &directory);

TableEntry standaloneExtractedRootEntry(
    const inspect::RootReport &root,
    const std::wstring &registeredDirectory);

std::vector<std::wstring> candidateTablesDirectories(
    const PortablePaths &paths);
std::vector<DiscoveredGame> discoverTableGames(const PortablePaths &paths,
                                                SessionLog *log);
std::vector<TableEntry> discoverRegisteredTables(
    const std::vector<std::wstring> &tableDirectories,
    SessionLog *log = nullptr);

struct TableFolderScan {
    std::vector<TableEntry> tables;
    std::wstring error;
};
// Inspect only the chosen folder and its immediate children, never ROM trees.
TableFolderScan scanTableFolders(const std::wstring &parent,
                                const std::atomic<bool> &cancel);

}  // namespace kiki::native
