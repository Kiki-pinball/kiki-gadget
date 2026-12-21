#pragma once
#include <atomic>
#include <filesystem>
#include <string>

namespace kiki::native::systems {
bool gameAccessDenied(const std::filesystem::path &game, const std::wstring &error);
// Call only after the user approves the displayed installation. Keep the old
// tree for rollback and publish at the same path so save identities stay put.
bool repairGameAccess(const std::filesystem::path &game, const std::atomic<bool> &cancel,
                      std::filesystem::path &backup, std::wstring &error);
}
