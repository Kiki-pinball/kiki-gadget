#define WIN32_LEAN_AND_MEAN
#include "UpdateJournal.h"

#include "../../../platform/windows/PortableEnvironment.h"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

/* The loop breaker behind "A verified Kiki update is downloaded and
 * ready" appearing forever: a prepared update whose helper keeps failing -
 * or whose application never exited for it - looks exactly like one that
 * was never tried, because preparedUpdateApplies only inspects hashes.
 * These attempt records live beside the journal and turn "still ready"
 * into "tried twice, set it aside and say why". */
namespace kiki::native::update {
namespace {

constexpr wchar_t kAttemptsName[] = L"helper-attempts.txt";
constexpr wchar_t kHelperLogName[] = L"update-helper.log";

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

}  // namespace

int preparedUpdateAttempts(const std::wstring &pendingDirectory) {
    std::ifstream input(fs::path(pendingDirectory) / kAttemptsName);
    int count = 0;
    if (!(input >> count) || count < 0) return 0;
    return count;
}

bool recordPreparedUpdateAttempt(const std::wstring &pendingDirectory,
                                 std::wstring *error) {
    const fs::path path = fs::path(pendingDirectory) / kAttemptsName;
    const int next = preparedUpdateAttempts(pendingDirectory) + 1;
    std::ofstream output(path, std::ios::trunc);
    output << next << "\n";
    if (!output) {
        setError(error, L"Could not record the update attempt in " +
                            path.wstring());
        return false;
    }
    return true;
}

bool quarantinePreparedUpdate(const std::wstring &pendingDirectory,
                              std::wstring *quarantinedPath,
                              std::wstring *error) {
    const fs::path pending = fs::path(pendingDirectory);
    const std::wstring leaf = pending.filename().wstring();
    if (leaf.rfind(L"pending-", 0) != 0) {
        setError(error, L"Not a pending update directory: " + pendingDirectory);
        return false;
    }
    const fs::path failed =
        pending.parent_path() / (L"failed-" + leaf.substr(8));
    std::error_code failure;
    fs::remove_all(failed, failure);  // an older quarantine of the same stamp
    if (!MoveFileExW(pending.c_str(), failed.c_str(),
                     MOVEFILE_WRITE_THROUGH)) {
        setError(error, L"Could not set the failing update aside: " +
                            windowsError(GetLastError()));
        return false;
    }
    if (quarantinedPath) *quarantinedPath = failed.wstring();
    return true;
}

std::wstring preparedUpdateFailureHint(const std::wstring &pendingDirectory) {
    std::ifstream input(fs::path(pendingDirectory) / kHelperLogName);
    std::string line, last;
    while (std::getline(input, line))
        if (!line.empty()) last = line;
    /* Session-log lines lead with a bracketed timestamp; the message after
     * it is the part worth showing. */
    const size_t close = last.find("] ");
    if (close != std::string::npos) last = last.substr(close + 2);
    return wide(last);
}

}  // namespace kiki::native::update
