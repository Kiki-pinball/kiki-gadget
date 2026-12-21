#pragma once

#include <string>
#include <string_view>
#include <vector>
#include <cstdint>
#include "modules/vpx/companion_files/CompanionFiles.h"

namespace kiki::native::table_companions {

enum class OverridePolicy { Ask, UseShared, KeepIndividual };
OverridePolicy parseOverridePolicy(std::wstring_view stored);

enum class ActionKind { Copy, MoveBackglass, ConvertScv, NixieIni };
struct Action {
    ActionKind kind;
    std::wstring source;
    std::wstring destination;
    std::uint64_t sourceStamp = 0;
};
struct Override {
    std::wstring source;
    std::wstring shared;
    std::uint64_t sourceStamp = 0;
    std::uint64_t sharedStamp = 0;
};
struct Plan {
    std::wstring directory;
    bool shared = false;
    companion_files::LayoutFormat layoutFormat = companion_files::LayoutFormat::ScoreView;
    // Destinations supplied by existing files.
    std::vector<std::wstring> carriedFiles;
    std::vector<Action> actions;
    std::vector<Override> overrides;
    std::vector<std::wstring> notes;
    std::vector<std::wstring> errors;
};

struct PreparationResult {
    std::vector<std::wstring> copied;
    std::vector<std::wstring> created;
    std::vector<std::wstring> backups;
    std::vector<std::wstring> errors;
};

// Remembered override consent does not suppress errors or display migrations.
bool needsReview(const Plan &plan, bool modeWasAsked, OverridePolicy policy);

// Plan without writing. Preserve originals and every existing destination.
Plan plan(const std::wstring &previousTable, const std::wstring &newTable,
          companion_files::Mode mode = companion_files::Mode::PerTable,
          companion_files::LayoutFormat format = companion_files::LayoutFormat::ScoreView,
          const std::wstring &globalIni = {});
// A compact review of the primary action, with the destination folder stated once.
std::wstring review(const Plan &plan);
// Empty unless a distinct table INI hides an existing folder INI. The key
// changes with either file's bytes so an acknowledgement never masks a new conflict.
std::wstring sharedIniOverrideKey(const std::wstring &table);

// Never replace destinations, including files created after planning.
PreparationResult apply(const Plan &plan, bool copyApproved, bool useSharedForSelectedTable = false);

}  // namespace kiki::native::table_companions
