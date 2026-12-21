#pragma once
#include <atomic>
#include <filesystem>
#include <string>

namespace kiki::gadget::table_authoring {
struct InspectionResult {
    std::string report;
    std::string error;
};

// Read-only review of the script VPX would load. It never executes VBScript.
InspectionResult inspectTable(const std::filesystem::path &applicationDir,
                              const std::filesystem::path &dataRoot,
                              const std::filesystem::path &tableFile,
                              const std::atomic<bool> &cancelled);
std::string authoringGuide();

// Pure script review shared by inspection and tests. Findings are references,
// not evidence that a branch runs or that physical geometry is correct.
std::string reviewScript(const std::string &script);
}
