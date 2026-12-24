#pragma once

#include <string>

namespace kiki::gadget_app {

struct GamePreparationSource {
    std::wstring directory, profile, tableFile, romRoot;
};

inline std::wstring gamePreparationIdentity(const GamePreparationSource &source) {
    std::wstring key;
    const auto append = [&key](const std::wstring &part) {
        key += std::to_wstring(part.size()) + L":" + part;
    };
    for (const auto &value : {source.directory, source.profile, source.tableFile, source.romRoot})
        append(value);
    return key;
}

} // namespace kiki::gadget_app
