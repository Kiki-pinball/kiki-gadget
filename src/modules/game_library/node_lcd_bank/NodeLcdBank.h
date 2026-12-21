#pragma once
#include "modules/launchpad/artwork/ArtworkDownload.h"
#include <string_view>

namespace kiki::native::node_lcd_bank {
inline constexpr wchar_t batmanProfile[] = L"BATMAN_66/1.14.0";
#ifndef KIKI_LCD_BANK_ID
#define KIKI_LCD_BANK_ID L""
#endif
inline constexpr wchar_t driveFileId[] = KIKI_LCD_BANK_ID;
const artwork::Pack &batmanPack();
bool supports(std::wstring_view profile);
std::wstring profileForImage(std::string_view game, std::string_view version);
enum class Action { Keep, Fetch, InspectOld, InspectFull, Repair };
struct Selection {
    std::wstring path, error;
    Action action = Action::Keep;
    std::wstring setting;
};
bool fullBankIdentity(std::string_view text);
bool supportsFullBank(const std::filesystem::path &emulator);
bool needsCache(const std::filesystem::path &data, const std::wstring &path);
// Optional worker step. Failure always leaves the loose images usable.
bool prepareCache(const std::filesystem::path &data, const std::wstring &path,
                  const artwork::Progress &progress = {});
Selection resolve(const std::filesystem::path &data, const std::wstring &profile,
                  const std::filesystem::path &table = {}, bool capable = true);
// Worker only. Return an empty path on success for unrecognized custom media.
bool ensure(const std::filesystem::path &data, const Selection &selection,
            const std::filesystem::path &archive, std::wstring *ready,
            std::wstring *error, const artwork::Progress &progress = {});
bool activate(const std::filesystem::path &table, const Selection &before,
              const std::wstring &ready, std::wstring *error);
bool configureTable(const std::filesystem::path &table, const std::wstring &bank,
                    std::wstring *error, bool replaceMissingSetting = false);
}
