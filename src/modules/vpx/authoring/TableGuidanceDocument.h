#pragma once
#include <string>
#include "TableGuidanceCatalog.h"
#include "platform/windows/style/Palette.h"

namespace kiki::native::workshop_document {
// Presentation only: source is carried unchanged to the renderer and never rewritten.
std::string html(const std::string &source, bool code, const tool_theme::Theme &theme, const std::string &sourcePath = {});
std::string topic(const gadget::workshop::Guidance &, bool code,
                  const tool_theme::Theme &);
}
