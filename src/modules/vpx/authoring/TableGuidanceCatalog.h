#pragma once
#include <set>
#include <string>
#include <vector>

namespace kiki::gadget::workshop {
struct Guidance {
    std::string id, title, category, source, revision, summary, text;
    std::string exampleSource = {}, exampleCode = {}, exampleNote = {};
};
std::string exampleCode(const Guidance &);
const std::vector<Guidance> &catalog();
std::vector<size_t> search(const std::string &query, const std::vector<Guidance> &entries = catalog());

std::string normalizeText(const std::string &);
} // namespace kiki::gadget::workshop
