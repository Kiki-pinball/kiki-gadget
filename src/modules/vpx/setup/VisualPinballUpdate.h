#pragma once

#include "VpxRelease.h"
#include "../../updates/sources/DriveArtifactCatalog.h"
#include "../../game_import/archive/zip/Zip.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace kiki::native::visual_pinball_update {

using Status = std::function<void(const std::wstring &)>;

// Leave the overall weighting to the host. Status strings are for people.
struct Progress {
    enum class Stage { Download, Verify, Unpack, Copy };
    Stage stage;
    std::uint64_t bytes = 0, totalBytes = 0;
    std::uint64_t files = 0, totalFiles = 0;
    std::wstring filename;
};
using OnProgress = std::function<void(const Progress &)>;

// The host release is independent of the signed Kiki support package.
inline constexpr std::uint64_t kHostBytes = 123671367;
drive_artifact::Candidate publicHost();

enum class RevisionComparison {
    Unknown,
    Older,
    Current,
    Newer,
};

// Updates resolve only the explicitly selected executable. Missing selections
// fail instead of discovering another installation or choosing a new folder.
bool existingInstallationRoot(const std::wstring &selectedExecutable,
                              std::wstring *root,
                              std::wstring *error = nullptr);

std::vector<std::uint64_t> installedVersion(const std::wstring &executable);
bool installedRevision(const std::wstring &executable,
                       std::uint64_t *revision,
                       std::wstring *versionText = nullptr);
std::wstring installationVersionProblem(const std::wstring &executable);
RevisionComparison compareVersion(
    const std::vector<std::uint64_t> &installed,
    const drive_artifact::Candidate &offered);
bool validateArchive(const std::vector<zip::ArchiveMember> &members,
                     std::wstring *error = nullptr);
std::wstring installationFolderName(
    const drive_artifact::Candidate &candidate);

/* The folder Kiki suggests for a new installation: `installationFolderName`
 * directly under `driveRoot` (for example "C:\\" gives
 * "C:\\VPinballX-10.9.0"). The user renames it in the setup prompt. */
std::wstring proposedInstallationFolder(
    const drive_artifact::Candidate &candidate, const std::wstring &driveRoot);

/* Why `folder` cannot receive a new installation, or "" when it can. The
 * folder must be a full path with a folder name after its drive or share,
 * must not be an existing file. Existing folders require overwrite confirmation
 * before installation, including repairs of the currently offered revision. */
std::wstring newInstallationFolderProblem(
    const std::wstring &folder, const drive_artifact::Candidate &candidate);

bool obtainArchive(const drive_artifact::Candidate &candidate,
                   const std::wstring &updateDirectory,
                   const Status &status,
                   const std::atomic_bool *cancel,
                   std::wstring *archive,
                   std::wstring *error = nullptr,
                   const OnProgress &onProgress = {});

// Unpacks a validated package into `destinationDirectory`, the folder the
// user named (see newInstallationFolderProblem for what is accepted).
bool installIntoNewDirectory(const std::wstring &archive,
                             const drive_artifact::Candidate &candidate,
                             const std::wstring &destinationDirectory,
                             const Status &status,
                             const std::atomic_bool *cancel,
                             std::wstring *installedExecutable,
                             bool *created,
                             std::wstring *error = nullptr,
                             bool overwriteConfirmed = false,
                             const OnProgress &onProgress = {});

// Copies a validated Visual Pinball package on top of an existing
// installation folder. The archive is unpacked into a staging folder under
// `stagingParent` and its executable revision is verified there, so the
// user's folder is touched only by the final copy. No backup copies are
// kept; VPinballX_BGFX64.exe is copied last so an interrupted copy never
// leaves a new executable beside old support files.
bool installOverExisting(const std::wstring &archive,
                         const drive_artifact::Candidate &candidate,
                         const std::wstring &installationRoot,
                         const std::wstring &stagingParent,
                         const Status &status,
                         const std::atomic_bool *cancel,
                         std::wstring *installedExecutable,
                         std::wstring *error = nullptr,
                         const OnProgress &onProgress = {});

}  // namespace kiki::native::visual_pinball_update
