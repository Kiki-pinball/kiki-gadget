#pragma once

#include <string>
#include <string_view>

namespace kiki::native::dialog_text {

// Native multiline EDIT controls require CRLF. Page/paragraph separators become
// blank lines in a scrolling dialog, preserving the surrounding text verbatim.
inline std::wstring forMultilineEdit(std::wstring_view text) {
    std::wstring result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        switch (text[i]) {
            case L'\r':
                if (i + 1 < text.size() && text[i + 1] == L'\n') ++i;
                result += L"\r\n";
                break;
            case L'\n':
            case L'\u2028':
                result += L"\r\n";
                break;
            case L'\f':
            case L'\u2029':
                result += L"\r\n\r\n";
                break;
            default:
                result += text[i];
        }
    }
    return result;
}

}  // namespace kiki::native::dialog_text
