#include "ImportPlan.h"
#include "../images/CardSupport.h"

#include "ImportPlanDetail.h"
#include "modules/game_import/images/ImageTools.h"
#include "platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::native::importplan {
namespace {

std::wstring lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t character) { return std::towlower(character); });
    return value;
}

enum class Destination { NewPath, RomSetFolder };

void assessDestination(Report *report, Destination destination) {
    if (destination == Destination::RomSetFolder) {
        std::error_code ec;
        if (fs::is_directory(report->destinationPath, ec))
            detail::add(report, "rom_folder", "satisfied", "The ROM folder exists.", report->destinationPath);
        else
            detail::add(report, "rom_folder_unavailable", "blocked",
                        "Choose an existing ROM folder.", report->destinationPath);
        return;
    }
    if (report->destinationExists)
        detail::add(report, "destination_collision", "blocked",
                    "The destination already exists; import requires a new path.",
                    report->destinationPath);
    else if (detail::parentIsDirectory(report->destinationPath))
        detail::add(report, "destination_no_collision", "satisfied",
                    "No destination entry or non-directory ancestor was found; creation access remains unverified.",
                    report->destinationPath);
    else
        detail::add(report, "destination_parent_unavailable", "blocked",
                    "The destination does not have an existing directory ancestor.",
                    report->destinationPath);
}

void detectPlatform(Report *report, const std::wstring &detectionPath) {
    if (!detectionPath.empty()) {
        std::wstring imageError;
        if (!imagetools::detectPlatform(detectionPath, &report->platform,
                                        &imageError))
            detail::add(report, "image_detection_failed", "blocked",
                        utf8(imageError), detectionPath);
        else
            detail::add(report, "platform", "satisfied",
                        "The source platform was identified as " +
                            report->platform + ".",
                        detectionPath);
        return;
    }
    if (report->sourceKind != "zip-archive") return;
    std::string message;
    if (!report->selectedMember.empty())
        message = report->cacheMode == "metadata_match_unverified"
            ? "The platform cannot be trusted until the retained raw cache content is verified against the archive member."
            : "The platform is determined when reading the selected archive member.";
    else
        message = "The platform cannot be determined until an eligible archive member is selected.";
    detail::add(report, "platform", "deferred", message);
}

void assessKey(Report *report) {
    report->keyRequired = 0;
    report->keyStatus = report->keyProvided ? "blocked" : "not_required";
    if (report->keyProvided)
        detail::add(report, "unsupported_key", "blocked",
                    "This build accepts open card images only.");
}

void finalizeStatus(Report *report) {
    if (!report->issues.empty()) report->status = "blocked";
    else if (report->cacheMode == "metadata_match_unverified")
        report->status = "requires_cache_verification";
    else if (report->sourceKind == "zip-archive" && report->platform.empty()) {
        report->status = "ready_after_expansion";
        report->ready = !report->selectedMember.empty();
    } else {
        report->status = "ready";
        report->ready = true;
    }
}

Report planImport(const std::wstring &source, const std::wstring &destination,
                  const std::wstring &rawCache, const std::string &imageMember,
                  const std::wstring &keyPath, Destination target) {
    Report report;
    report.sourcePath = detail::absolutePath(source);
    report.resolvedSource = detail::resolvedPath(source);
    report.destinationPath = detail::absolutePath(destination);
    report.resolvedDestination = detail::resolvedPath(destination);
    report.destinationExists = detail::entryExists(report.destinationPath);
    report.requestedMember = imageMember;
    report.keyProvided = !keyPath.empty();
    if (card::hasReader && report.keyProvided) {
        report.keyPath = detail::absolutePath(keyPath);
        report.resolvedKey = detail::resolvedPath(keyPath);
        std::error_code failure;
        report.keyFilePresent = fs::is_regular_file(report.keyPath, failure);
    }
    if (!rawCache.empty()) {
        report.cachePath = detail::absolutePath(rawCache);
        report.resolvedCache = detail::resolvedPath(rawCache);
        report.cacheCreationAccess = "unverified";
    }

    std::error_code failure;
    const bool sourceAvailable =
        fs::is_regular_file(report.resolvedSource, failure);
    if (sourceAvailable)
        detail::add(&report, "source_available", "satisfied",
                    "The selected source is available.", report.resolvedSource);
    else
        detail::add(&report, "source_unavailable", "blocked",
                    "The selected source is not an available regular file.",
                    report.resolvedSource);
    assessDestination(&report, target);

    std::wstring detectionPath;
    const std::wstring sourceLower = lower(report.sourcePath);
    if (sourceAvailable && sourceLower.size() >= 4 &&
        sourceLower.compare(sourceLower.size() - 4, 4, L".zip") == 0) {
        detail::planArchiveSource(&report, rawCache, imageMember, target == Destination::RomSetFolder);
    } else if (sourceAvailable) {
        report.sourceKind = "raw-image";
        if (!imageMember.empty())
            detail::add(&report, "image_member_not_applicable", "blocked",
                        "--image-member is valid only for a zip archive.",
                        wide(imageMember));
        if (!rawCache.empty()) {
            report.cacheMode = "invalid";
            detail::add(&report, "raw_cache_not_applicable", "blocked",
                        "--raw-cache is valid only for a zip archive.",
                        report.cachePath);
        }
        detectionPath = report.resolvedSource;
    }
    detectPlatform(&report, detectionPath);
    if (target == Destination::RomSetFolder && report.platform == "spike1")
        detail::add(&report, "unsupported_rom_set", "blocked",
                    "This image cannot be installed as a ROM set.", report.sourcePath);
    if (!detectionPath.empty()) {
        // Optional enrichment: a readable raw-image identity lets callers
        // name the destination before installation. Failure is not an issue;
        // the identity simply stays unknown.
        imagetools::ImageIdentity identity;
        if (imagetools::readImageIdentity(
                detectionPath,
                report.keyFilePresent ? report.resolvedKey : std::wstring(),
                &identity, nullptr)) {
            report.gameId = identity.gameId;
            report.gameVersion = identity.version;
            report.identityKnown = true;
        }
    }
    assessKey(&report);
    finalizeStatus(&report);
    return report;
}

}  // namespace

Report plan(const std::wstring &source, const std::wstring &destination,
            const std::wstring &rawCache, const std::string &imageMember,
            const std::wstring &keyPath) {
    return planImport(source, destination, rawCache, imageMember, keyPath, Destination::NewPath);
}

Report planRomSet(const std::wstring &source, const std::wstring &imagesDirectory,
                  const std::wstring &keyPath) {
    return planImport(source, imagesDirectory, {}, {}, keyPath, Destination::RomSetFolder);
}

}  // namespace kiki::native::importplan
