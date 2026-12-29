#pragma once

namespace kiki::native::notifications {

inline constexpr wchar_t insiderKey[] = L"insider-connected-introduction";
inline constexpr wchar_t insiderTitle[] = L"How Kiki IC works";
inline constexpr wchar_t insiderMessage[] =
    L"This tab can be used entirely offline. Kiki\u2019s built-in IC support lets you save your progress, "
    L"track high scores and earn achievements in supported games, all without connecting to Stern\u2019s "
    L"servers. You can view your scores, achievements and progress in both Gadget and the VPX plugin.\r\n\r\n"
    L"We also offer an optional online service that lets you take your profile to other cabinets "
    L"and share your high scores and achievements with friends and the wider Kiki community.*\r\n\r\n"
    L"To get started online, visit ic.kiki-pinball.com, create an account and player profile, "
    L"then connect your profile to Kiki.\r\n\r\n"
    L"Local profiles and progress remain on your computer and are separate from online profiles.\r\n\r\n"
    L"* Online multiplayer features are also planned for a future release.";

} // namespace kiki::native::notifications
