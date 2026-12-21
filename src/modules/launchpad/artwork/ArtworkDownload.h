#pragma once
#include "ArtworkAvailability.h"
#include <functional>

namespace kiki::native::artwork {
using Progress = std::function<bool(const std::wstring &, unsigned)>;
enum class PublicTopper { Dungeons, Venom };
bool prepareTopper(const std::filesystem::path &data, PublicTopper game,
                   std::wstring *error, const Progress &progress);
#ifdef KIKI_LATEST_FOLDER_URL
inline constexpr wchar_t folderUrl[] = KIKI_LATEST_FOLDER_URL;
#else
inline constexpr wchar_t folderUrl[] = L"";
#endif
bool install(const std::filesystem::path &data, const Pack &pack,
              const std::filesystem::path &archive, std::wstring *error,
              const Progress &progress = {});
bool download(const std::filesystem::path &data, const Pack &pack,
               std::wstring *error, const Progress &progress = {},
               const std::wstring &sourceFileId = {});
}
