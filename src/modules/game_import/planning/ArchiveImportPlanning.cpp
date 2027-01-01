#include "ImportPlanDetail.h"

#include "platform/windows/PortableEnvironment.h"

#include <algorithm>

namespace kiki::native::importplan::detail {

void planArchiveSource(Report *report, const std::wstring &rawCache,
                       const std::string &imageMember, bool romSet) {
    report->sourceKind = "zip-archive";
    report->cacheMode = "deferred";
    std::wstring archiveError;
    if (!zip::inspectImageMembers(report->resolvedSource,
                                  &report->eligibleMembers, &archiveError)) {
        add(report, "invalid_archive", "blocked", utf8(archiveError),
            report->resolvedSource);
        return;
    }
    if (!imageMember.empty()) {
        const size_t count = static_cast<size_t>(std::count_if(
            report->eligibleMembers.begin(), report->eligibleMembers.end(),
            [&](const auto &member) { return member.name == imageMember; }));
        if (!count)
            add(report, "image_member_unavailable", "blocked",
                "The requested archive member is not an eligible disk image.",
                wide(imageMember));
        else if (count != 1)
            add(report, "archive_member_duplicate", "blocked",
                "The requested archive member name occurs more than once.",
                wide(imageMember));
        else
            report->selectedMember = imageMember;
    } else if (report->eligibleMembers.size() == 1) {
        report->selectedMember = report->eligibleMembers.front().name;
    } else if (report->eligibleMembers.empty()) {
        add(report, "archive_has_no_image", "blocked",
            "The archive contains no .raw or .iso disk image.",
            report->resolvedSource);
    } else {
        add(report, "archive_member_ambiguous", "blocked",
            "The archive contains multiple disk images; select one explicitly.",
            report->resolvedSource);
    }
    if (report->selectedMember.empty()) return;

    add(report, "archive_member", "satisfied",
        "The archive member is selected explicitly or unambiguously.",
        wide(report->selectedMember));
    const auto selected = std::find_if(
        report->eligibleMembers.begin(), report->eligibleMembers.end(),
        [&](const auto &member) {
            return member.name == report->selectedMember;
        });
    report->selectedIdentity = *selected;
    report->hasSelectedIdentity = true;
    if (romSet && zip::canStreamCard(selected->size, selected->stored)) {
        report->cacheMode = "stream";
        add(report, "raw_cache", "satisfied",
            "Read the card directly from the ZIP. Encrypted cards require temporary storage.");
        return;
    }
    if (rawCache.empty()) {
        report->cacheMode = "temporary";
        add(report, "raw_cache", "satisfied",
            "A temporary raw cache will be allocated during extraction and removed when extraction exits.");
        return;
    }

    report->cacheManifestPath = report->cachePath + L".spike-extract.json";
    report->cachePartialPath = report->cachePath + L".partial";
    for (const auto &path : {report->cachePath, report->cacheManifestPath,
                             report->cachePartialPath})
        if (entryExists(path)) report->cacheCollisions.push_back(path);
    if (entryExists(report->cachePartialPath)) {
        report->cacheMode = "collision";
        add(report, "raw_cache_collision", "blocked",
            "An incomplete raw-cache artifact already exists.",
            report->cachePartialPath);
    } else if (cacheMatches(report->cachePath, report->cacheManifestPath,
                            report->selectedIdentity)) {
        report->cacheMode = "metadata_match_unverified";
        add(report, "raw_cache_content", "deferred",
            "The retained raw cache has matching size and sidecar metadata, but its content has not been verified.",
            report->cachePath);
    } else if (entryExists(report->cachePath) ||
               entryExists(report->cacheManifestPath)) {
        report->cacheMode = "collision";
        add(report, "raw_cache_collision", "blocked",
            "Existing raw-cache artifacts are not bound by matching metadata to this archive member.",
            report->cacheCollisions.front());
    } else {
        report->cacheMode = "create";
        add(report, "raw_cache_no_collision", "satisfied",
            "No raw-cache artifact collision was found; creation access remains unverified.",
            report->cachePath);
    }
    if (!parentIsDirectory(report->cachePath))
        add(report, "raw_cache_parent_unavailable", "blocked",
            "The raw cache does not have an existing directory ancestor.",
            report->cachePath);
    if (inside(report->destinationPath, report->cachePath))
        add(report, "cache_destination_overlap", "blocked",
            "The raw cache must be outside the destination root.",
            report->cachePath);
}

}  // namespace kiki::native::importplan::detail
