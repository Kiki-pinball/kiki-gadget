#include "ProductEdition.h"

namespace kiki::product {

const Edition edition{
#ifdef _WIN32
    "kiki-plugin.dll",
    L"kiki-plugin.dll",
#elif defined(__APPLE__)
    "kiki-plugin.dylib",
    L"kiki-plugin.dylib",
#else
    "kiki-plugin.so",
    L"kiki-plugin.so",
#endif
    L"\\Kiki\\KikiData",
    L"Kiki.Gadget.UI.v1",
    L"Kiki.Gadget.Activate.v1",
    "public",
    true,
    "kiki-gadget.exe",
    L"kiki-gadget.exe",
    nullptr,
    false,
};

}  // namespace kiki::product
