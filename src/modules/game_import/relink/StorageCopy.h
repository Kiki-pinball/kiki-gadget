#pragma once
#include <filesystem>

namespace kiki::native::table_storage {
// Copy without following reparse points, preserving directory case semantics.
// Verification runs against the detached original before its cleanup.
void copyTree(const std::filesystem::path &source, const std::filesystem::path &stage,
              const std::filesystem::path &destination, const std::filesystem::path &logical);
void verifyTree(const std::filesystem::path &source, const std::filesystem::path &destination,
                const std::filesystem::path &original, const std::filesystem::path &logical);
}
