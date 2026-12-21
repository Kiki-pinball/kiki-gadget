#pragma once

#include <string>
#include <vector>

namespace kiki::native::update {

struct PreparedFile {
    std::string component;
    std::wstring name;
    std::wstring source;
    std::wstring target;
    std::string installedSha256;
    std::string payloadSha256;
};

// All payloads must already be downloaded. The function re-verifies both the
// installed and prepared bytes, retains originals only for transaction
// rollback, and removes those temporary originals after a successful update.
// Payloads, installation and backups may reside on different volumes; copies
// are hash-checked and published by a destination-local rename before removal
// of the source. Failed moves retain the source for rollback/retry.
bool applyPreparedUpdate(const std::vector<PreparedFile> &files,
                         const std::wstring &backupDirectory,
                         std::wstring *error = nullptr);

}  // namespace kiki::native::update
