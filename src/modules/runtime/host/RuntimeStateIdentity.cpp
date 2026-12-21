#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace kiki::native::detail {

namespace {

// The VPX plugin (kiki::game_library) derives a state's installation id from
// the machine profile id: GAME/VERSION becomes game-version with the game
// part lower-cased. Both hosts must agree on the id byte for byte, so the
// character rules are the plugin's.
bool profileGameCharacter(wchar_t value) {
    return (value >= L'A' && value <= L'Z') ||
           (value >= L'0' && value <= L'9') || value == L'_';
}

bool profileVersionCharacter(wchar_t value) {
    return (value >= L'A' && value <= L'Z') ||
           (value >= L'a' && value <= L'z') ||
           (value >= L'0' && value <= L'9') ||
           value == L'.' || value == L'_' || value == L'-';
}

constexpr const wchar_t *kStateMarker = L".kiki-state-v1";

std::string markerContents(const std::string &installationId) {
    return "format=1\ninstallation_id=" + installationId + "\n";
}

std::string markerInstallationId(const std::string &contents) {
    const std::string key = "installation_id=";
    const std::size_t at = contents.find(key);
    if (at == std::string::npos) return {};
    const std::size_t end = contents.find('\n', at);
    return contents.substr(at + key.size(),
                           end == std::string::npos ? std::string::npos
                                                    : end - at - key.size());
}

// Numeric version components without trailing zeros, so "1.17" and
// "1.17.0" compare equal; empty when a component is not a number.
std::vector<unsigned long> versionComponents(const std::string &version) {
    std::vector<unsigned long> components;
    std::size_t start = 0;
    while (start <= version.size()) {
        const std::size_t dot = version.find('.', start);
        const std::string part = version.substr(
            start, dot == std::string::npos ? std::string::npos : dot - start);
        if (part.empty() || part.find_first_not_of("0123456789") != std::string::npos)
            return {};
        components.push_back(std::strtoul(part.c_str(), nullptr, 10));
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    while (!components.empty() && components.back() == 0) components.pop_back();
    return components;
}

/* Whether two installation ids name the same game and release under
 * different version spellings: an older Gadget stamped a Spike 1 state
 * "ghostbusters_le-1.17" from the image's loose version while the plugin
 * keys it "ghostbusters_le-1.17.0". Anything else is a different game or
 * release and stays foreign. */
bool sameReleaseSpelledDifferently(const std::string &existing,
                                   const std::string &expected) {
    const std::size_t existingDash = existing.find('-');
    const std::size_t expectedDash = expected.find('-');
    if (existingDash == std::string::npos || expectedDash == std::string::npos)
        return false;
    if (existing.substr(0, existingDash) != expected.substr(0, expectedDash))
        return false;
    const auto left = versionComponents(existing.substr(existingDash + 1));
    const auto right = versionComponents(expected.substr(expectedDash + 1));
    return !left.empty() && left == right;
}

}  // namespace

bool installationIdFromProfileId(const std::wstring &profileId,
                                 std::string *installationId,
                                 std::wstring *error) {
    if (installationId) installationId->clear();
    const size_t separator = profileId.find(L'/');
    if (profileId.empty() || separator == std::wstring::npos ||
        separator == 0 || separator + 1 >= profileId.size() ||
        profileId.find(L'/', separator + 1) != std::wstring::npos ||
        profileId[separator + 1] < L'0' || profileId[separator + 1] > L'9') {
        if (error)
            *error = L"Machine profile ID must use the exact GAME/VERSION form: " +
                     profileId;
        return false;
    }
    std::string id;
    id.reserve(profileId.size());
    for (size_t index = 0; index < profileId.size(); index++) {
        const wchar_t value = profileId[index];
        if (index == separator) {
            id.push_back('-');
            continue;
        }
        const bool game = index < separator;
        if (game ? !profileGameCharacter(value) : !profileVersionCharacter(value)) {
            if (error)
                *error = L"Machine profile ID contains an invalid character: " +
                         profileId;
            return false;
        }
        const bool upper = game && value >= L'A' && value <= L'Z';
        id.push_back(static_cast<char>(upper ? value + (L'a' - L'A') : value));
    }
    if (installationId) *installationId = id;
    return true;
}

// The VPX plugin stamps every state it seeds with <state>\.kiki-state-v1 and
// keys the state to that installation id. Gadget seeds states through its
// own path, so it writes the same marker, from the canonical runtime profile
// id (the one a table's LoadKiki names); otherwise a game first started here
// could not start in VPX. An existing marker is never rewritten.
bool ensureStateIdentityMarker(const std::wstring &statePath,
                               const std::wstring &profileId,
                               std::wstring *error) {
    std::string installationId;
    if (!installationIdFromProfileId(profileId, &installationId, error))
        return false;
    const std::string expected = markerContents(installationId);
    const std::filesystem::path marker =
        std::filesystem::path(statePath) / kStateMarker;
    std::error_code failure;
    const bool present = std::filesystem::exists(marker, failure);
    if (failure) {
        if (error)
            *error = L"Cannot inspect the state identity marker " +
                     marker.wstring() + L": " + wide(failure.message());
        return false;
    }
    if (present) {
        std::ifstream input(marker, std::ios::binary);
        const std::string contents((std::istreambuf_iterator<char>(input)),
                                   std::istreambuf_iterator<char>());
        if (!input.is_open() || input.bad()) {
            if (error)
                *error = L"Cannot read the state identity marker " +
                         marker.wstring();
            return false;
        }
        if (contents == expected) return true;
        // The same state under the canonical spelling is still this game's
        // state; restamp it so the Gadget and the VPX plugin share it.
        if (!sameReleaseSpelledDifferently(markerInstallationId(contents),
                                           installationId)) {
            if (error)
                *error = L"Writable state " + statePath +
                         L" carries an identity marker that does not name " +
                         wide(installationId) +
                         L"; left as is (Visual Pinball may refuse this state).";
            return false;
        }
    }
    const std::filesystem::path temporary =
        std::filesystem::path(statePath) / L".kiki-state-v1.tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        output << expected;
        output.flush();
        if (!output) {
            std::filesystem::remove(temporary, failure);
            if (error)
                *error = L"Cannot write the state identity marker " +
                         marker.wstring();
            return false;
        }
    }
    std::filesystem::rename(temporary, marker, failure);
    if (failure) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        if (error)
            *error = L"Cannot publish the state identity marker " +
                     marker.wstring() + L": " + wide(failure.message());
        return false;
    }
    return true;
}

}  // namespace kiki::native::detail
