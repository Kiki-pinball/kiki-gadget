#pragma once

#include <string>

namespace kiki::gadget_app {

// Lexical sanity check for a user-chosen table file: it must be a .vpx path
// inside the game's folder, but it does not need to appear in the discovered
// table-file list. Existence is checked separately by the caller.
bool vpxTableFileInsideGameFolder(const std::wstring &path,
                                  const std::wstring &gameDirectory);

}  // namespace kiki::gadget_app
