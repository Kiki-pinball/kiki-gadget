#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "DialogTheme.h"

#include <functional>
#include <string>

namespace kiki::native::text_entry {

/* How a text prompt behaves beyond its title and instruction. The defaults
 * give the compact single-value prompt; a prompt that needs explanation
 * adds `detail`, and one that accepts only certain values supplies
 * `problemWith`, which returns the reason a trimmed value is rejected or
 * "" to accept it. */
struct Options {
    std::wstring acceptLabel = L"Save name";
    /* Body text under the instruction; "" keeps the compact layout. */
    std::wstring detail;
    // Optional browser/help action; it leaves the prompt and typed value intact.
    std::wstring linkLabel;
    std::function<void()> onLink;
    /* Shown when the trimmed value is empty and no `problemWith` is set. */
    std::wstring emptyValueMessage = L"Enter a value.";
    std::function<std::wstring(const std::wstring &)> problemWith;
    int textLimit = 160;
    bool multiline = false;
    bool sensitive = false; // Mask entry and erase temporary text buffers.
};

bool show(HWND owner, const std::wstring &windowTitle,
          const std::wstring &instruction, const std::wstring &initialValue,
          std::wstring *value, DialogTheme theme = {}, Options options = {});

}  // namespace kiki::native::text_entry
