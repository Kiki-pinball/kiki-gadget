#pragma once

#include "../../../core/PreparedUpdateInstaller.h"

#include <string>
#include <vector>

namespace kiki::native::update {

struct UpdateJournal {
    std::wstring applicationExecutable;
    std::wstring pendingDirectory;
    std::wstring backupDirectory;
    std::vector<PreparedFile> files;
    // Schema 2 binds the Public VPX package to the application restart.
    // Paths for both artifacts are fixed children of the pending directory.
    std::wstring vpxExecutable;
    std::string supportSha256;
    std::string feedSha256;
    bool paired() const { return !vpxExecutable.empty(); }
};

inline constexpr wchar_t supportArchive[] = L"support.zip";
inline constexpr wchar_t supportEnvelope[] = L"kiki-stable-feed.json";

bool writeUpdateJournal(const std::wstring &path,
                        const UpdateJournal &journal,
                        std::wstring *error = nullptr);
bool readUpdateJournal(const std::wstring &path, UpdateJournal *journal,
                       std::wstring *error = nullptr);
// A saved transaction is resumable only for this executable, unchanged
// installed targets, and intact staged payloads. Does not modify any files.
bool preparedUpdateApplies(const std::wstring &journalPath,
                           const std::wstring &applicationExecutable,
                           std::wstring *error = nullptr);
// Only cleans transactions whose payload is installed and no staged payload
// remains. Incomplete updates and unrelated files are retained.
bool cleanupCompletedUpdate(const std::wstring &journalPath,
                             const std::wstring &applicationExecutable,
                             std::wstring *error = nullptr);

/* How many times this prepared update's helper has been started without
 * the update completing; 0 when never, or when the count is unreadable.
 * The count lives beside the journal, so a re-downloaded update starts
 * fresh. */
int preparedUpdateAttempts(const std::wstring &pendingDirectory);
/* Recorded just before the helper starts, so an install that never
 * finishes - the application would not exit, the helper could not replace
 * a file - still leaves evidence that stops the offer from looping. */
bool recordPreparedUpdateAttempt(const std::wstring &pendingDirectory,
                                 std::wstring *error = nullptr);
/* Sets a repeatedly failing prepared update aside by renaming its
 * "pending-*" directory to "failed-*", which the startup scan ignores.
 * Nothing is deleted, so the helper log stays inspectable. */
bool quarantinePreparedUpdate(const std::wstring &pendingDirectory,
                              std::wstring *quarantinedPath = nullptr,
                              std::wstring *error = nullptr);
/* The helper log's last line, for telling the user why an update kept
 * failing; empty when the helper never got far enough to say. */
std::wstring preparedUpdateFailureHint(const std::wstring &pendingDirectory);

}  // namespace kiki::native::update
