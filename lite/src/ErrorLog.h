#pragma once

namespace kiki::lite::errors {
inline constexpr char fileName[] = "kiki-gadget-error.log";

// Install once before starting the UI or a background process. No file is
// created until an error is recorded. Context names must have static lifetime.
void install() noexcept;
void context(const char *name) noexcept;
void record(const char *source, const char *detail) noexcept;
enum class Location { Portable, Temporary, Unavailable };
Location currentException(const char *source) noexcept;
} // namespace kiki::lite::errors
