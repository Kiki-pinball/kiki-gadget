#include "TableGuidanceCatalog.h"
#include "TableGuidanceCatalogData.h"
#include "TableGuidanceLibrary.h"
#include <algorithm>
#include <cctype>
#include <sstream>

namespace kiki::gadget::workshop {
namespace {
std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}
}

const Publication &bundledPublication() {
    static const Publication library = [] {
        Publication result;
        std::string error;
        decodePublication(kBundledPublication, &result, &error);
        return result;
    }();
    return library;
}
const std::vector<Guidance> &catalog() { return bundledPublication().topics; }
std::string normalizeText(const std::string &text) {
    std::string result;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\r') result += text[i];
        else if (i + 1 == text.size() || text[i + 1] != '\n') result += '\n';
    }
    return result;
}
std::vector<size_t> search(const std::string &query, const std::vector<Guidance> &entries) {
    std::istringstream words(lower(query));
    std::vector<std::string> terms;
    for (std::string word; words >> word;) terms.push_back(word);
    std::vector<size_t> result;
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto &entry = entries[i];
        const auto haystack = lower(entry.title + " " + entry.category + " " + entry.summary + " " + entry.text + " " + entry.exampleCode);
        if (std::all_of(terms.begin(), terms.end(), [&](const auto &term) {
                return haystack.find(term) != std::string::npos;
            })) result.push_back(i);
    }
    return result;
}
std::string exampleCode(const Guidance &entry) {
    if (!entry.exampleCode.empty()) return entry.exampleCode;
    std::string result;
    size_t cursor = 0;
    while ((cursor = entry.text.find("```", cursor)) != std::string::npos) {
        const auto start = entry.text.find('\n', cursor);
        if (start == std::string::npos) break;
        const auto end = entry.text.find("```", start + 1);
        if (end == std::string::npos) break;
        const auto language = entry.text.substr(cursor + 3, start - cursor - 3);
        if (language == "vbscript" || language == "vbs" || language == "python") {
            if (!result.empty()) result += "\n\n";
            result += entry.text.substr(cursor, end + 3 - cursor);
        }
        cursor = end + 3;
    }
    return result;
}
}
