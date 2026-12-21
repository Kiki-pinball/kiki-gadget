#include "ExtractedGameArtwork.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <limits>
#include <string_view>

namespace fs = std::filesystem;

namespace kiki::launchpad::dashboard::extracted_game_artwork {
namespace {

constexpr std::size_t kMaximumVisitedEntries = 12000;

struct KnownPlayfield {
    std::wstring_view rootIdentity;
    std::wstring_view fileName;
};

constexpr KnownPlayfield kKnownPlayfields[]{
    {L"batman-", L"batman_playfield.png"},
    {L"iron_maiden_le-", L"iron_maiden_le_playfield.png"},
    {L"james_bond_60th_le-", L"scaled_playfield.png"},
    {L"james_bond_le-", L"bond_le_playfield.png"},
    {L"metallica_spike-", L"metallica_playfield_with_handle_cropped.png"},
    {L"star_wars_le-", L"star_wars_2017_le_playfield.png"},
    {L"uncanny_xmen_le-", L"xmen_pre_playfield_scaled.png"},
};

std::wstring lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t character) {
                       return std::towlower(character);
                   });
    std::replace(value.begin(), value.end(), L'\\', L'/');
    return value;
}

bool supportedImage(const fs::path &path) {
    const std::wstring extension = lower(path.extension().wstring());
    return extension == L".png" || extension == L".jpg" ||
           extension == L".jpeg" || extension == L".bmp" ||
           extension == L".gif" || extension == L".tif" ||
           extension == L".tiff";
}

int score(const std::wstring &rootIdentity, const fs::path &path) {
    const std::wstring fileName = lower(path.filename().wstring());
    const std::wstring fullPath = lower(path.wstring());
    for (const auto &known : kKnownPlayfields) {
        if (rootIdentity.find(known.rootIdentity) != std::wstring::npos &&
            fileName == known.fileName)
            return 10000;
    }

    int result = std::numeric_limits<int>::min();
    if (fileName.find(L"playfield") != std::wstring::npos) {
        result = 1000;
        if (fullPath.find(L"/test/") != std::wstring::npos ||
            fullPath.find(L"/testmode/") != std::wstring::npos)
            result += 100;
        if (rootIdentity.find(L"_le-") != std::wstring::npos) {
            if (fileName.find(L"_le_") != std::wstring::npos)
                result += 80;
            if (fileName.find(L"_pro_") != std::wstring::npos)
                result -= 160;
        }
    } else if (fileName == L"gamelogo.png" &&
               fullPath.find(L"/assets/lcd/") != std::wstring::npos) {
        result = 100;
    }
    return result;
}

}  // namespace

std::wstring discover(const std::wstring &extractedRoot) {
    std::error_code failure;
    const fs::path games = fs::path(extractedRoot) / L"games";
    if (!fs::is_directory(games, failure)) return {};

    int bestScore = std::numeric_limits<int>::min();
    std::wstring bestPath;
    const std::wstring rootIdentity =
        lower(fs::path(extractedRoot).filename().wstring());
    std::size_t visited = 0;
    for (fs::directory_iterator game(
             games, fs::directory_options::skip_permission_denied, failure),
         gameEnd;
         !failure && game != gameEnd && visited < kMaximumVisitedEntries;
         game.increment(failure)) {
        std::error_code typeFailure;
        if (!game->is_directory(typeFailure) || typeFailure) continue;
        const fs::path assets = game->path() / L"assets";
        if (!fs::is_directory(assets, typeFailure) || typeFailure) continue;
        fs::recursive_directory_iterator item(
            assets, fs::directory_options::skip_permission_denied,
            typeFailure);
        const fs::recursive_directory_iterator end;
        while (!typeFailure && item != end &&
               visited++ < kMaximumVisitedEntries) {
            const fs::directory_entry entry = *item;
            item.increment(typeFailure);
            std::error_code fileFailure;
            if (!entry.is_regular_file(fileFailure) || fileFailure ||
                !supportedImage(entry.path()))
                continue;
            const int candidateScore = score(rootIdentity, entry.path());
            const std::wstring candidatePath = entry.path().wstring();
            if (candidateScore > bestScore ||
                (candidateScore == bestScore && !candidatePath.empty() &&
                 (bestPath.empty() ||
                  lower(candidatePath) < lower(bestPath)))) {
                bestScore = candidateScore;
                bestPath = candidatePath;
            }
        }
    }
    return bestScore >= 100 ? bestPath : std::wstring();
}

}  // namespace kiki::launchpad::dashboard::extracted_game_artwork
