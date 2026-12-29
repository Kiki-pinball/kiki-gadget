#pragma once
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace kiki::native::achievements {

struct GameReport {
    std::string game, state, value;
    unsigned slot = 0, ball = 0;
    uint64_t when = 0;
    // Preserve the runtime identifiers before preparing the legacy list labels.
    std::string model = game;
    std::string key = state == "award" ? value : std::string();
    std::string score() const {
        auto result = value;
        for (size_t end = value.size(); end > 3; end -= 3) result.insert(end - 3, ",");
        return result;
    }
};

inline std::vector<GameReport> gameReports(const std::string &data) {
    std::vector<GameReport> result;
    std::istringstream stream(data);
    std::string line;
    auto number = [](const std::string &s, auto &value) {
        auto parsed = std::from_chars(s.data(), s.data()+s.size(), value);
        return parsed.ec == std::errc{} && parsed.ptr == s.data()+s.size();
    };
    while (std::getline(stream, line)) {
        std::vector<std::string> fields;
        std::istringstream row(line);
        std::string part;
        while (std::getline(row, part, '\t')) fields.push_back(part);
        if (fields.size() < 3 || fields.front().empty() || fields[2].empty()) continue;
        GameReport report{fields[0], fields[1], fields[2]};
        if (report.state == "score" || report.state == "award") {
            if (report.state=="award" && fields.size()==4) {
                if (!number(fields[3],report.when) || !report.when || report.when>9999999999ull) continue;
            } else if (fields.size()!=3) continue;
        } else if ((report.state!="reported" && report.state!="final" && report.state!="aborted") ||
                   fields.size()!=7 || !number(fields[4],report.slot) || report.slot<1 || report.slot>4 ||
                   !number(fields[5],report.ball) || report.ball>999 || !number(fields[6],report.when)) continue;
        uint64_t score;
        if (report.state!="award" && !number(report.value,score)) continue;
        std::replace(report.game.begin(),report.game.end(),'_',' ');
        if (report.state=="award") std::replace(report.value.begin(),report.value.end(),'_',' ');
        result.push_back(std::move(report));
    }
    return result;
}
} // namespace kiki::native::achievements
