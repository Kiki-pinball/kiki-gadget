#pragma once

namespace kiki::native::notifications {

inline constexpr wchar_t insiderKey[] = L"insider-connected-introduction";
inline constexpr wchar_t insiderTitle[] = L"How Insider Connected works";
inline constexpr wchar_t insiderMessage[] =
    L"Kiki emulates Insider Connected on this computer. Create a local player, then choose Log in "
    L"to use that profile in a running game.\r\n\r\n"
    L"The emulator never connects to Stern's servers. Your player, scores and achievements stay "
    L"on this computer and will never sync with a Stern account.\r\n\r\n"
    L"Artwork is optional. Gadget contacts Stern for images only when you confirm a download "
    L"for the selected game's badges or for avatars in player setup.";

} // namespace kiki::native::notifications
