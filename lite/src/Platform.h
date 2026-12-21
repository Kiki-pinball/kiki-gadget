#pragma once

#include "Workflow.h"

namespace kiki::lite {
bool unpackBundle(const fs::path &destination, Task &task, std::wstring &error);
bool verifySupport(const fs::path &plugin, std::wstring &error);
} // namespace kiki::lite

namespace kiki::lite::platform {
#ifdef _WIN32
void explainLookupFailure(Task &task, std::wstring &error);
#else
#ifdef KIKI_KIT_UPDATES
bool runTool(std::vector<std::string> args);
#endif
bool unpackBundledTar(const fs::path &archive, const fs::path &destination, Task &task, std::wstring &error);
#endif
bool transferCard(const Image &image, const fs::path &file, Task &task, std::wstring &error);
std::vector<std::uint64_t> version(const fs::path &executable);
bool hasKiki(const Installation &host);
bool unpackHost(const fs::path &work, const fs::path &destination, Task &task, std::wstring &error);
bool unpackSupport(const fs::path &source, const fs::path &destination, Task &task, std::wstring &error,
                   unsigned start = 5);
} // namespace kiki::lite::platform
