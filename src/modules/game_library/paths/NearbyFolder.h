#pragma once

#include <initializer_list>
#include <string>

/* Where a file or folder picker should open. Every picker in the Gadget is
 * reached from something the user already has (a selected table, its
 * extracted game, the tables folder, the VPX installation), so the dialog
 * lands on the nearest of those instead of wherever Windows last was. */
namespace kiki::native::nearby {

/* The first candidate that exists, in order. A candidate may be a file (its
 * folder counts) or a folder; empty entries are skipped. Returns "" when
 * nothing exists, and the dialog then opens wherever Windows remembers. */
std::wstring folder(std::initializer_list<std::wstring> candidates);

/* The table root above an extracted game root laid out as
 * <table>\kiki\images\<game>-<version>. Returns "" when the path is not
 * shaped that way, so a caller never lands three folders up an unrelated
 * tree. */
std::wstring tableRootAboveRomRoot(const std::wstring &romRoot);

// The user's shell Downloads folder, or "" when Windows has none.
std::wstring shellDownloadsFolder();

}  // namespace kiki::native::nearby
