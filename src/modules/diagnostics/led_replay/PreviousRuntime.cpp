#include "PreviousRuntime.h"

#include <filesystem>
#include <system_error>

namespace kiki::native::previous_runtime {
namespace fs = std::filesystem;

// The outgoing DLL can support more platforms than this installation.
// Leave old snapshots untouched and never use them as implicit defaults.
bool setAside(const std::wstring &, const std::wstring &,
              const std::function<void(const std::wstring &)> &) {
    return false;
}

std::wstring previousRuntime(const std::wstring &, const std::wstring &) {
    return {};
}

}  // namespace kiki::native::previous_runtime
