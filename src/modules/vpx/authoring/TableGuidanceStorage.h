#pragma once
#include "platform/windows/PortableEnvironment.h"
#include "TableGuidanceCatalog.h"
#include "TableGuidanceLibrary.h"
#include <string>

namespace kiki::native::workshop_storage {
bool loadPublication(const std::wstring &dataRoot, gadget::workshop::Publication *, std::wstring *error);
bool savePublication(const std::wstring &dataRoot, const gadget::workshop::Publication &, std::wstring *error);
}
