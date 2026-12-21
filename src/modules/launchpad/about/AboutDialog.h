#pragma once

#include "AboutComponents.h"

#include "platform/windows/dialogs/DialogTheme.h"

#include <windows.h>

#include <string>

namespace kiki::native::about {

/* Opens the About page over `owner`. The installed plugin and runtime files
 * are digested on a worker after the page appears, so the page reports the
 * libraries that are really on disk without blocking its first paint. */
void show(HWND owner, const std::wstring &version,
          const InstalledComponents &installed, DialogTheme theme = {});

}  // namespace kiki::native::about
