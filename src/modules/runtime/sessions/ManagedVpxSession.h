#pragma once

#include "../../../platform/windows/PortableEnvironment.h"

#include "../launch/RomLaunch.h"

#include <cstdint>
#include <string>
#include <vector>

namespace kiki::native::managed_vpx {

struct SidecarLease {
    std::wstring tableIni;
    std::wstring recoveryDirectory;
    std::wstring originalCopy;
    std::wstring managedCopy;
    std::wstring journal;
    std::uint16_t port = 0;
};

std::wstring existingTableSidecar(const std::wstring &tableFile);

// An unambiguous local VBS override owns the profile, as it does in VPX.
// Legacy INI metadata and the library identity are fallbacks.
std::wstring resolvedTableProfileId(const std::wstring &tableFile,
                                    const std::wstring &fallbackProfileId);

// Resolves the writable state directory exactly as the VPX plugin does. The
// matching table sidecar's StatesPath wins; otherwise the versioned library
// layout is used, except for an existing legacy kiki/root installation.
std::wstring resolvedTableStatePath(const std::wstring &tableFile,
                                    const std::wstring &fallbackProfileId,
                                    bool selectedRom = false);

// Matching ROM root, including ImagesPath and the legacy kiki/root layout.
// In the versioned library, prefer the named ROM set, then the installation
// ZIP, then the extracted folder and finally its verified game-directory alias.
std::wstring resolvedTableImagePath(const std::wstring &tableFile,
                                    const std::wstring &fallbackProfileId,
                                    const std::vector<rom_launch::RuntimeProfileCatalogEntry> &profiles = {});

// Existing installations in this table's configured state root, including
// versions other than the library's inferred profile. Never creates folders.
std::vector<std::wstring> existingTableStatePaths(
    const std::wstring &tableFile, const std::wstring &fallbackProfileId,
    std::wstring *error = nullptr);

std::uint16_t chooseAvailableLoopbackPort(std::wstring *error = nullptr);

/* What the Topper window shows for this session. A layout path writes
 * [Plugin.Kiki] TopperLayout; the suppressors write explicitly blank
 * TopperVideo/TopperLayout values so a persistently installed source stays
 * quiet for this session. The lease's byte-exact restore returns the sidecar
 * to its persistent state afterward. */
struct TopperHandoff {
    std::wstring layoutPath;
    bool suppressVideo = false;
    bool suppressLayout = false;
    bool suppressImage = false;
};

// Port zero normally leases only presentation. Native hosts explicitly enable
// Kiki while disabling unsupported toolkit attachment for the duration of a lease.
// Leave any user-supplied CPU setting in the table INI intact.
// Startup messages: -1 leaves the table's own setting alone, 0 hides, 1 shows.
bool prepareSidecarLease(const PortablePaths &paths,
                         const std::wstring &tableIni,
                         std::uint16_t port,
                         SidecarLease *lease,
                         std::wstring *error = nullptr,
                         const TopperHandoff &topper = {},
                         bool nativeWithoutToolkit = false,
                         int showStartupMessages = -1);

bool restoreSidecarLease(const SidecarLease &lease,
                         std::wstring *error = nullptr);

bool recoverInterruptedSidecarLease(const PortablePaths &paths,
                                    std::wstring *error = nullptr);

}  // namespace kiki::native::managed_vpx
