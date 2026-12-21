#pragma once

#include <windows.h>
#include <functional>
#include <string>

namespace kiki::gadget_app::private_library {

inline constexpr wchar_t invitation[] =
    L"Sign in with Google to see files shared with your account. "
    L"Your browser will open to complete sign-in.";
inline constexpr wchar_t signIn[] = L"Sign in with Google";
inline constexpr wchar_t waiting[] = L"Finish signing in with Google in your browser, then return here.";
inline constexpr wchar_t noInvitation[] = L"No files are shared with this Google account. You can try another account.";

enum class State { SignedOut, MissingClient, Unchecked, Checking, Waiting, Cancelling, Connected, CatalogUnavailable, NotInvited,
                   Reauthenticate, Unavailable, SigningOut, SignOutFailed };

struct Presentation {
    const wchar_t *description;
    const wchar_t *action;
    bool cancel = false;
    bool retry = false;
};

inline Presentation present(State state, bool saved) {
    switch (state) {
    case State::MissingClient:
        return {L"Google sign-in is not configured on this installation. You can import the Google Desktop client file supplied for Gadget.", L"Google app setup..."};
    case State::Unchecked: return {L"Access has not been checked.", L"Switch account", false, true};
    case State::Checking: return {L"Checking access to the Shared Library...", nullptr, true};
    case State::Waiting: return {waiting, nullptr, true};
    case State::Cancelling: return {L"Cancelling...", nullptr};
    case State::SigningOut: return {L"Signing out...", nullptr};
    case State::Connected:
        return {L"Connected to the Shared Library. Check for Updates shows available runtimes.", L"Switch account", false, true};
    case State::CatalogUnavailable:
        return {L"Signed in. Gadget couldn't check all shared downloads. Try again later.", L"Switch account", false, true};
    case State::NotInvited: return {noInvitation, L"Use another account"};
    case State::Reauthenticate: return {L"Your saved sign-in has expired. Sign in again to continue.", signIn};
    case State::Unavailable:
        return {L"Could not check access. Check your connection and try again.",
                saved ? L"Switch account" : signIn, false, saved};
    case State::SignOutFailed: return {L"Could not sign out. Please try again.", L"Switch account"};
    case State::SignedOut: return {invitation, signIn};
    }
    return {invitation, signIn};
}

struct Outcome {
    bool ok = false;
    bool needsSignIn = false;
    std::wstring error;
    bool notInvited = false;
};

// Prepare runs on the window thread, work runs on a cancellable worker.
using Prepare = std::function<bool(HWND, std::wstring &)>;
using Work = std::function<Outcome(bool checkSaved, const std::function<bool()> &cancelled)>;

bool show(HWND owner, const std::wstring &palette, bool hasSavedAccount,
          const Prepare &prepare, const Work &work);

} // namespace kiki::gadget_app::private_library
