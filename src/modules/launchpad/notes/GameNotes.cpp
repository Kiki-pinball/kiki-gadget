#include "GameNotes.h"

#include <algorithm>
#include <cwctype>

namespace kiki::native::game_notes {
namespace {

std::wstring gameFamilyKey(std::wstring_view value) {
    std::wstring key(value.substr(0, value.find(L'/')));
    std::transform(key.begin(), key.end(), key.begin(),
                   [](wchar_t character) { return std::towupper(character); });
    return key;
}

}  // namespace

const std::vector<Note> &catalog() {
    // Each note states something a person would otherwise report as a bug.
    static const std::vector<Note> notes{
    };
    return notes;
}

const Note *noteFor(std::wstring_view gameIdOrProfileId) {
    const std::wstring key = gameFamilyKey(gameIdOrProfileId);
    if (key.empty()) return nullptr;
    for (const Note &note : catalog())
        if (key == note.gameFamily || key.rfind(note.gameFamily + L"_", 0) == 0) return &note;
    return nullptr;
}

}  // namespace kiki::native::game_notes
