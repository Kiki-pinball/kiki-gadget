#include "BackglassInstall.h"
#include "MediaCatalog.h"

namespace kiki::native::backglass {
media_installation::Installed installedBackglassMedia(const std::wstring &table) {
    media_installation::migrateLegacySources(table);
    media_installation::Installed installed;
    if (backglassInstalled(table, &installed.path))
        installed.source = media_installation::catalog().read(installed.path);
    return installed;
}

bool recordBackglassSource(const std::wstring &table, const std::wstring &installed,
                          const media_installation::Source &source, std::wstring *error) {
    return media_installation::catalog().record(installed, source, error) &&
        media_installation::migrateLegacySources(table, error);
}
} // namespace kiki::native::backglass
