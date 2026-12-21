#include "QuickSwitch.h"

#include <algorithm>
#include <cwctype>
#include <limits>
#include <string_view>

namespace kiki::native::quick_switch {
namespace {

struct NormalizedName {
    std::vector<std::wstring> tokens;
};

std::wstring normalizedToken(std::wstring token) {
    if (token == L"btn") return L"button";
    if (token == L"lt" || token == L"l") return L"left";
    if (token == L"rt" || token == L"r") return L"right";
    return token;
}

NormalizedName normalize(std::wstring_view name) {
    NormalizedName result;
    std::wstring token;
    const auto finishToken = [&]() {
        if (token.empty()) return;
        token = normalizedToken(std::move(token));
        if (token != L"sw" && token != L"switch" && token != L"cabinet")
            result.tokens.push_back(std::move(token));
        token.clear();
    };
    for (wchar_t character : name) {
        if (std::iswalnum(character))
            token.push_back(std::towlower(character));
        else
            finishToken();
    }
    finishToken();
    return result;
}

bool has(const NormalizedName &name, std::wstring_view token) {
    return std::any_of(name.tokens.begin(), name.tokens.end(),
                       [&](const std::wstring &candidate) {
                           return candidate == token;
                       });
}

bool hasAny(const NormalizedName &name,
            std::initializer_list<std::wstring_view> tokens) {
    return std::any_of(tokens.begin(), tokens.end(),
                       [&](std::wstring_view token) { return has(name, token); });
}

bool containsOnly(const NormalizedName &name,
                  std::initializer_list<std::wstring_view> allowed) {
    return std::all_of(name.tokens.begin(), name.tokens.end(),
                       [&](const std::wstring &token) {
                           return std::any_of(
                               allowed.begin(), allowed.end(),
                               [&](std::wstring_view candidate) {
                                   return candidate == token;
                               });
                       });
}

int scoreStart(const NormalizedName &name) {
    if (!has(name, L"start") ||
        hasAny(name, {L"tournament", L"tourney", L"mission", L"mode",
                      L"multiball", L"feature"}) ||
        !containsOnly(name, {L"start", L"button", L"game", L"player"}))
        return -1;
    if (name.tokens == std::vector<std::wstring>{L"start", L"button"})
        return 1000;
    if (name.tokens == std::vector<std::wstring>{L"start"}) return 990;
    return has(name, L"button") ? 950 : 900;
}

int scoreCoin(const NormalizedName &name) {
    if (!has(name, L"coin") ||
        hasAny(name, {L"door", L"interlock", L"meter", L"enable",
                      L"lockout", L"reject", L"ticket"}))
        return -1;
    if (has(name, L"left")) return 1000;
    if (hasAny(name, {L"first", L"1"})) return 980;
    if (has(name, L"center")) return 950;
    if (has(name, L"right")) return 900;
    return name.tokens.size() == 1 ? 850 : 800;
}

int scoreServiceSelect(const NormalizedName &name) {
    if (has(name, L"enter") && has(name, L"menu") &&
        containsOnly(name, {L"enter", L"menu", L"button"}))
        return 980;
    if (!hasAny(name, {L"service", L"test"}) ||
        hasAny(name, {L"plus", L"minus", L"back", L"escape"}))
        return -1;
    if (has(name, L"select")) return 1000;
    if (has(name, L"enter")) return 980;
    return name.tokens.size() <= 2 ? 800 : -1;
}

int scoreServiceDirection(const NormalizedName &name,
                          std::wstring_view primary,
                          std::wstring_view alternate = {}) {
    // Some cabinet navigation buttons also adjust volume outside the menu.
    // Require the complete cabinet label so headphone controls cannot match.
    if ((primary == L"up" || primary == L"down") &&
        has(name, primary) && has(name, L"volume") && has(name, L"button") &&
        containsOnly(name, {primary, L"volume", L"button"}))
        return 980;
    const bool service = hasAny(name, {L"service", L"test"});
    if (!service ||
        hasAny(name, {L"backpanel", L"backbox", L"volume"}) ||
        (!has(name, primary) && (alternate.empty() || !has(name, alternate))))
        return -1;
    if (has(name, primary)) return 1000;
    return !alternate.empty() && has(name, alternate) ? 980 : -1;
}

int scoreFlipper(const NormalizedName &name, std::wstring_view side) {
    if (!has(name, side) || !has(name, L"flipper") ||
        hasAny(name, {L"eos", L"upper", L"up", L"top", L"mini", L"dr"}) ||
        !containsOnly(name, {side, L"flipper", L"button", L"lower"}))
        return -1;
    if (has(name, L"button")) return 1000;
    return name.tokens.size() == 2 ? 950 : 900;
}

int score(Action action, const NormalizedName &name) {
    switch (action) {
        case Action::Start: return scoreStart(name);
        case Action::Coin: return scoreCoin(name);
        case Action::ServiceSelect: return scoreServiceSelect(name);
        case Action::ServiceBack:
            return std::max(scoreServiceDirection(name, L"back", L"escape"), scoreServiceDirection(name, L"exit"));
        case Action::ServiceMinus:
            return std::max(scoreServiceDirection(name, L"minus", L"decrease"), scoreServiceDirection(name, L"down"));
        case Action::ServicePlus:
            return std::max(scoreServiceDirection(name, L"plus", L"increase"), scoreServiceDirection(name, L"up"));
        case Action::LeftFlipper: return scoreFlipper(name, L"left");
        case Action::RightFlipper: return scoreFlipper(name, L"right");
        case Action::ActionButton:
            if (has(name, L"launch") && has(name, L"button") &&
                containsOnly(name, {L"launch", L"ball", L"button"})) return 980;
            return has(name, L"action") &&
                containsOnly(name, {L"action", L"button", L"center"})
                    ? 1000 : -1;
    }
    return -1;
}

}  // namespace

std::optional<Resolution> resolve(
    Action action, const std::vector<Candidate> &candidates) {
    const Candidate *best = nullptr;
    int bestScore = std::numeric_limits<int>::min();
    for (const Candidate &candidate : candidates) {
        if (candidate.manualId.empty() || candidate.name.empty()) continue;
        const int candidateScore = score(action, normalize(candidate.name));
        if (candidateScore < 0) continue;
        if (!best || candidateScore > bestScore ||
            (candidateScore == bestScore &&
             (candidate.name < best->name ||
              (candidate.name == best->name &&
               candidate.manualId < best->manualId)))) {
            best = &candidate;
            bestScore = candidateScore;
        }
    }
    return best ? std::optional<Resolution>(
                      Resolution{best->manualId, best->name})
                : std::nullopt;
}

const wchar_t *actionName(Action action) {
    switch (action) {
        case Action::Start: return L"Start";
        case Action::Coin: return L"Coin";
        case Action::ServiceSelect: return L"Service Select";
        case Action::ServiceBack: return L"Service Back";
        case Action::ServiceMinus: return L"Service Minus";
        case Action::ServicePlus: return L"Service Plus";
        case Action::LeftFlipper: return L"Left Flipper";
        case Action::RightFlipper: return L"Right Flipper";
        case Action::ActionButton: return L"Action Button";
    }
    return L"Quick switch";
}

}  // namespace kiki::native::quick_switch
