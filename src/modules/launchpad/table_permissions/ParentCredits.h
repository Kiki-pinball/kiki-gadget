#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

namespace kiki::native::table_permissions {

// A modification can point at an older release or a different game. Only
// explicit VPS table-file parent IDs establish that relationship. Resolve
// after the entire catalog has been read so file order and mirrors don't matter.
class ParentCredits {
public:
    void record(const std::wstring &file, const std::wstring &parent,
                const std::vector<std::wstring> &authors) {
        if (file.empty()) return;
        const auto [it, inserted] = files_.try_emplace(file, Source{parent, authors});
        if (!inserted) it->second.ambiguous = true;
    }

    std::vector<std::wstring> forFile(const std::wstring &file) const {
        auto current = files_.find(file);
        if (current == files_.end() || current->second.ambiguous || current->second.parent.empty()) return {};
        std::set<std::wstring> visited{file};
        std::set<std::wstring> seen(current->second.authors.begin(), current->second.authors.end());
        std::vector<std::wstring> names;
        while (!current->second.parent.empty()) {
            current = files_.find(current->second.parent);
            if (current == files_.end() || current->second.ambiguous || !visited.insert(current->first).second) break;
            for (const auto &name : current->second.authors)
                if (!name.empty() && seen.insert(name).second) names.push_back(name);
        }
        return names;
    }

private:
    struct Source {
        std::wstring parent;
        std::vector<std::wstring> authors;
        bool ambiguous = false;
    };
    std::map<std::wstring, Source> files_;
};

} // namespace kiki::native::table_permissions
