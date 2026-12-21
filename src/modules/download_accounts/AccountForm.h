#pragma once

#include "platform/windows/DpiScaling.h"

namespace kiki::native::account_form {

// The Options panel and the inline download prompt own different sessions.
// Both use the same native credential fields and a two-line privacy note.
struct Fields { int nameLabel, name, passwordLabel, password, note; };

inline void layout(HWND window, Fields fields, int left, int top, int width) {
    const auto dpi = dpi_scaling::forWindow(window);
    const auto place = [&](int id, int x, int y, int w, int h) {
        dpi_scaling::place(GetDlgItem(window, id), dpi, {left+x, top+y, w > 0 ? w : 1, h}, true);
    };
    constexpr int offset = 130;
    place(fields.nameLabel, 0, 0, offset-12, 38);
    place(fields.name, offset, 0, width-offset, 38);
    place(fields.passwordLabel, 0, 52, offset-12, 38);
    place(fields.password, offset, 52, width-offset, 38);
    place(fields.note, 0, 106, width, 36);
}

} // namespace kiki::native::account_form
