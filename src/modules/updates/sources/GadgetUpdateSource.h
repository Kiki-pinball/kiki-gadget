#pragma once

#include <string>

namespace kiki::native::gadget_update_source {

std::wstring migrateRetiredDefaultWhilePreservingCustomSource(
    const std::wstring &savedSource,
    const std::wstring &embeddedDefaultSource);

}  // namespace kiki::native::gadget_update_source
