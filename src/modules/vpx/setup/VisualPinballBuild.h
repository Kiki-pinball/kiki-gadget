#pragma once
#include "VisualPinballUpdate.h"
#include "modules/updates/sources/PipelineBuild.h"

namespace kiki::native::visual_pinball_update {
inline constexpr char repository[]="vpinball/vpinball";
struct VpxBuild {
    uint64_t run = 0;
    drive_artifact::Candidate candidate;
    pipeline::Artifact archive;
    RevisionComparison comparison = RevisionComparison::Unknown;
};

bool releaseBuild(const json::Value &list, const std::vector<uint64_t> &installed, VpxBuild &build);
bool latestBuild(const std::vector<uint64_t> &installed, const std::filesystem::path &work,
                 const std::atomic<bool> &cancel, VpxBuild &build);
} // namespace kiki::native::visual_pinball_update
