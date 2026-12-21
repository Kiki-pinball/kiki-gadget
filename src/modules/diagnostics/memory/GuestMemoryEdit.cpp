#include "GuestMemoryEdit.h"

#include <cwctype>
#include <iomanip>
#include <sstream>
#include <utility>

namespace kiki::native::guest_memory {

std::wstring formatHexBytes(const std::vector<std::uint8_t> &bytes) {
    std::wostringstream stream;
    stream << std::uppercase << std::hex << std::setfill(L'0');
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        if (index && index % 16u == 0) stream << L"\r\n";
        else if (index) stream << L' ';
        stream << std::setw(2) << static_cast<unsigned>(bytes[index]);
    }
    return stream.str();
}

bool parseHexBytes(const std::wstring &text,
                   std::vector<std::uint8_t> *bytes) {
    if (!bytes) return false;
    bytes->clear();
    int high = -1;
    for (const wchar_t character : text) {
        if (std::iswspace(character) || character == L',' || character == L';')
            continue;
        int digit = -1;
        if (character >= L'0' && character <= L'9') digit = character - L'0';
        else if (character >= L'a' && character <= L'f')
            digit = character - L'a' + 10;
        else if (character >= L'A' && character <= L'F')
            digit = character - L'A' + 10;
        else {
            bytes->clear();
            return false;
        }
        if (high < 0) high = digit;
        else {
            bytes->push_back(static_cast<std::uint8_t>((high << 4) | digit));
            high = -1;
        }
    }
    if (high >= 0 || bytes->empty()) {
        bytes->clear();
        return false;
    }
    return true;
}

bool EditJournal::resetWhenSessionChanges(std::uint64_t sessionId) {
    if (sessionId == sessionId_) return false;
    sessionId_ = sessionId;
    edits_.clear();
    return true;
}

void EditJournal::clear() {
    edits_.clear();
}

void EditJournal::remember(AppliedEdit edit) {
    edits_.push_back(std::move(edit));
    if (edits_.size() > 64u) edits_.erase(edits_.begin());
}

const AppliedEdit *EditJournal::last() const {
    return edits_.empty() ? nullptr : &edits_.back();
}

void EditJournal::forgetLast() {
    if (!edits_.empty()) edits_.pop_back();
}

}  // namespace kiki::native::guest_memory
