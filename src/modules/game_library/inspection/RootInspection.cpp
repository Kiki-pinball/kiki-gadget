#include "RootInspectionDetail.h"

namespace fs = std::filesystem;

namespace kiki::native::inspect {

using namespace detail;

RootReport inspectForImport(const std::wstring &path) {
    return inspectRoot(path, InspectionDepth::Identity);
}

RootReport inspectRoot(const std::wstring &selected, InspectionDepth depth) {
    RootReport report;
    report.path = absolute(selected);
    const fs::path root(report.path);
    std::error_code failure;
    if (fs::is_regular_file(root, failure)) {
        return inspectRomSetRoot(report.path, depth);
    }
    if (!fs::is_directory(root, failure)) {
        report.kind = "unrecognized";
        report.layoutStatus = "unrecognized";
        issue(&report, "not_a_directory", "The selected path is not a directory.");
        return report;
    }
    return inspectExtractedRoot(report.path, depth);
}

}  // namespace kiki::native::inspect
