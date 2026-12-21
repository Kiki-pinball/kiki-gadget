#pragma once
#include "PipelineBuild.h"
#include "modules/updates/journal/UpdateJournal.h"
#include "modules/updates/download/UpdateProgress.h"

namespace kiki::native::pipeline {
// Only the standard Actions build opts into in-place pipeline updates.
// Developer builds may contain adapters and catalogs absent from the feed.
bool usePipelineUpdates(const std::wstring &signedFeed);

// Move a verified download without replacing an existing file. Concurrent
// downloads may win the name between the initial lookup and publication.
bool saveBuildCopy(const fs::path &file, const fs::path &target, const std::string &sha256,
                   fs::path &saved, std::wstring &error);

// Until the user accepts the restart, nothing is discoverable as a saved
// update. The existing Gadget helper takes ownership after commit().
class GadgetUpdate {
public:
    GadgetUpdate() = default;
    GadgetUpdate(const GadgetUpdate &) = delete;
    GadgetUpdate &operator=(const GadgetUpdate &) = delete;
    ~GadgetUpdate();

    bool stage(const fs::path &archive, const Artifact &expected,
               const fs::path &executable, const fs::path &dataRoot,
               const std::wstring &id, std::wstring &error);
    // An executable already extracted and verified by its caller. It is staged
    // only if its bytes still have this SHA-256.
    bool stageExecutable(const fs::path &file, const std::string &sha256,
                         const fs::path &executable, const fs::path &dataRoot,
                         const std::wstring &id, std::wstring &error);
    bool prepareSupport(const std::wstring &vpx, const std::string &envelope, bool requested,
                        const update_progress::Notify &progress, std::wstring &error);
    bool paired() const { return journal.paired(); }
    bool commit(std::wstring &helper, std::wstring &plan, std::wstring &error);
private:
    fs::path payload() const;
    bool reserve(const fs::path &executable, const fs::path &dataRoot, const std::wstring &id,
                 std::wstring &error);
    bool record(const fs::path &executable, const fs::path &dataRoot, const std::wstring &id,
                const std::string &expected, std::wstring &error);
    fs::path pending;
    update::UpdateJournal journal;
};

// Both the checklist and the signed-feed updater stage into the same journal.
bool prepareSupport(update::UpdateJournal &journal, const std::wstring &vpx,
                    const std::string &envelope, bool requested,
                    const update_progress::Notify &progress, std::wstring &error);
bool installPrepared(const update::UpdateJournal &journal, std::wstring &error);
} // namespace kiki::native::pipeline
