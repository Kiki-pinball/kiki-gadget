#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::game_notes {

// A short, game-specific thing a player should know before or while a ROM
// runs, shown on the selected-game card and at both Gadget and VPX launch.
// Caution notes describe behaviour that looks like a fault but is normal for
// that machine; Info notes describe a one-time requirement.
enum class Tone { Info, Caution };

struct Note {
    // Kiki game family the note applies to, matched as a prefix of the
    // uppercase game id, so LE, Premium and Pro share one note.
    std::wstring gameFamily;
    Tone tone;
    std::wstring title;
    std::wstring text;
    bool hideWithAchievementArtwork = false;
};

inline std::wstring notificationKey(const Note &note) {
    return L"game-note:" + note.gameFamily + L":v1";
}

const std::vector<Note> &catalog();

// Accepts a Kiki profile id ("GODZILLA_LE/1.16.0"), a game id
// in either case, or an extracted folder name; returns null when no note
// applies.
const Note *noteFor(std::wstring_view gameIdOrProfileId);

}  // namespace kiki::native::game_notes
