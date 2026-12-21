#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"

#include "../loading/RuntimeInstallation.h"
#include "../loading/MachineLibraryNames.h"

#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <cstring>
#include <filesystem>
#include <memory>
#include <set>

namespace kiki::native::detail {

std::wstring findRuntime(const PortablePaths &paths,
                         const std::wstring &requestedPath,
                         const std::wstring &vpxExecutable) {

    return engine::Engine::locate(paths.applicationDirectory, vpxExecutable, requestedPath).wstring();

}

}  // namespace kiki::native::detail
