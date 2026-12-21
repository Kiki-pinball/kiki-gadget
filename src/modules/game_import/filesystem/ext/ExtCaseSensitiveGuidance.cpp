#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "Ext.h"

#include "../../../../platform/windows/PortableEnvironment.h"

namespace kiki::native::ext {

// Single source of truth for the message shown when a destination cannot be
// flagged case-sensitive, shared by ext image extraction and the
// case-sensitive ZIP destination used for .kiki-rom packages. The remedy
// depends on the failure code: ERROR_ACCESS_DENIED means the account lacks
// the "Delete subfolders and files" right that the flag requires on the
// parent folder (Modify is not enough), while the unsupported-operation
// codes can also mean that Windows' WSL-backed per-directory case-sensitivity
// support is disabled, even when the destination is on NTFS.
std::wstring caseSensitiveDestinationGuidance(unsigned long windowsErrorCode,
                                              const std::wstring &destination) {
    const std::wstring rationale =
        L"Stern Linux images can contain distinct files such as "
        L"xt_CONNMARK.h and xt_connmark.h, so extracting without case "
        L"sensitivity would corrupt the game root. ";
    if (windowsErrorCode == ERROR_ACCESS_DENIED) {
        return L"Windows refused permission to enable case-sensitive "
               L"filenames in " + destination + L". " + rationale +
               L"This account needs Full Control (specifically \"Delete "
               L"subfolders and files\") on the destination's parent "
               L"folder; grant it once with: icacls \"" +
               directoryOf(destination) +
               L"\" /grant \"%USERNAME%:(OI)(CI)F\" or choose a "
               L"destination inside your own user profile, which already "
               L"permits it.";
    }
    if (windowsErrorCode == ERROR_INVALID_PARAMETER ||
        windowsErrorCode == ERROR_NOT_SUPPORTED ||
        windowsErrorCode == ERROR_INVALID_FUNCTION) {
        return L"Windows cannot enable case-sensitive filenames in " +
               destination + L". " + rationale +
               L"If the destination is on an NTFS drive, open PowerShell "
               L"as Administrator and run: Enable-WindowsOptionalFeature "
               L"-Online -FeatureName Microsoft-Windows-Subsystem-Linux. "
               L"Restart Windows, then retry the import; no Linux "
               L"distribution needs to be installed. If the destination is "
               L"not on NTFS, choose a folder on an NTFS drive. " +
               windowsError(windowsErrorCode);
    }
    return L"Cannot enable case-sensitive filenames in " + destination +
           L". " + rationale + windowsError(windowsErrorCode);
}

}  // namespace kiki::native::ext
