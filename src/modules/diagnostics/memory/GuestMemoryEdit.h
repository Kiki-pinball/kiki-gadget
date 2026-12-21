#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace kiki::native::guest_memory {

struct AppliedEdit {
    std::uint64_t address = 0;
    std::uint64_t topologyGeneration = 0;
    std::vector<std::uint8_t> before;
    std::vector<std::uint8_t> after;
    bool usedProtectionOverride = false;
};

std::wstring formatHexBytes(const std::vector<std::uint8_t> &bytes);
bool parseHexBytes(const std::wstring &text,
                   std::vector<std::uint8_t> *bytes);

class EditJournal {
public:
    bool resetWhenSessionChanges(std::uint64_t sessionId);
    void clear();
    void remember(AppliedEdit edit);
    const AppliedEdit *last() const;
    void forgetLast();
    bool empty() const { return edits_.empty(); }
    std::size_t size() const { return edits_.size(); }

private:
    std::uint64_t sessionId_ = 0;
    std::vector<AppliedEdit> edits_;
};

}  // namespace kiki::native::guest_memory
