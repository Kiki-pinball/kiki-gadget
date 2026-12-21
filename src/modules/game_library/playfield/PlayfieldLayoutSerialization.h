#pragma once

#include "PlayfieldLayout.h"

#include <iosfwd>
#include <string_view>

namespace kiki::game_library::playfield {

bool loadLayoutText(std::string_view bytes, Layout *layout,
                    std::wstring *error);
bool loadLayoutFile(const std::wstring &path, Layout *layout,
                    std::wstring *error);
void writeLayoutJson(std::ostream &output, const Layout &layout);

}  // namespace kiki::game_library::playfield
