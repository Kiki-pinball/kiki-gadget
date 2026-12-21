#pragma once

#include "Workflow.h"

namespace kiki::lite::platform {
bool downloadHost(const std::wstring &name, std::uint64_t bytes, const char *sha256,
                  const fs::path &path, Task &task, std::wstring &error);
} // namespace kiki::lite::platform
