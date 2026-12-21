#include "ScenarioCatalogDetail.h"

#include <cwchar>

namespace kiki::native::playtest::detail {

bool parseInteger(std::wstring_view text, int minimum, int maximum,
                  int *value) {
    if (!value || text.empty()) return false;
    std::wstring owned(text);
    wchar_t *end = nullptr;
    const long parsed = wcstol(owned.c_str(), &end, 10);
    if (!end || end == owned.c_str() || *end || parsed < minimum ||
        parsed > maximum)
        return false;
    *value = static_cast<int>(parsed);
    return true;
}

bool parseIntegerWithBasePrefix(std::wstring_view text, int minimum,
                                int maximum, int *value) {
    if (!value || text.empty()) return false;
    std::wstring owned(text);
    wchar_t *end = nullptr;
    const long parsed = wcstol(owned.c_str(), &end, 0);
    if (!end || end == owned.c_str() || *end || parsed < minimum ||
        parsed > maximum)
        return false;
    *value = static_cast<int>(parsed);
    return true;
}

bool parseSeconds(std::wstring_view text, int *milliseconds) {
    if (!milliseconds || text.empty()) return false;
    std::wstring owned(text);
    wchar_t *end = nullptr;
    const double seconds = wcstod(owned.c_str(), &end);
    if (!end || end == owned.c_str() || *end || seconds < 0.0 ||
        seconds > 3600.0)
        return false;
    *milliseconds = static_cast<int>(seconds * 1000.0 + 0.5);
    return true;
}

bool parseTimedSwitchPath(const std::wstring &text,
                          std::vector<TimedSwitch> *switches) {
    if (!switches || text.empty()) return false;
    switches->clear();
    std::size_t start = 0;
    bool completed = false;
    while (start <= text.size() && switches->size() < 256u) {
        const std::size_t comma = text.find(L',', start);
        std::wstring token = text.substr(
            start, comma == std::wstring::npos ? std::wstring::npos
                                                : comma - start);
        TimedSwitch parsed;
        const std::size_t delay = token.rfind(L'@');
        if (delay != std::wstring::npos) {
            if (!parseInteger(token.substr(delay + 1), 0, 60000,
                              &parsed.beforeMs))
                return false;
            token.resize(delay);
        }
        if (token.empty()) return false;
        parsed.manualId = std::move(token);
        switches->push_back(std::move(parsed));
        if (comma == std::wstring::npos) {
            completed = true;
            break;
        }
        start = comma + 1;
    }
    return completed && !switches->empty();
}

bool parseOutputConditions(const std::wstring &text,
                           std::vector<OutputCondition> *conditions) {
    if (!conditions || text.empty()) return false;
    conditions->clear();
    std::size_t start = 0;
    while (start <= text.size() && conditions->size() < 256u) {
        const std::size_t comma = text.find(L',', start);
        const std::wstring token = text.substr(
            start, comma == std::wstring::npos ? std::wstring::npos
                                                : comma - start);
        const std::size_t colon = token.find(L':');
        const std::size_t equals = token.rfind(L'=');
        if (colon == std::wstring::npos || equals == std::wstring::npos ||
            colon == 0 || equals <= colon + 1 || equals + 1 >= token.size())
            return false;
        OutputCondition condition;
        condition.kind = token.substr(0, colon);
        condition.identity = token.substr(colon + 1, equals - colon - 1);
        condition.expectedValue = token.substr(equals + 1);
        conditions->push_back(std::move(condition));
        if (comma == std::wstring::npos) break;
        start = comma + 1;
    }
    return !conditions->empty();
}

}  // namespace kiki::native::playtest::detail
