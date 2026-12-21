#pragma once
#include "PortableEnvironment.h"

namespace kiki::native {
bool initializePathsInDirectory(PortablePaths *paths, const std::wstring& directory,
                                std::wstring *error);
}
