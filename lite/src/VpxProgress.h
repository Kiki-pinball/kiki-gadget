#pragma once

#include "Progress.h"
#include "Strings.h"
#include "Workflow.h"
#include "modules/vpx/setup/VisualPinballUpdate.h"

namespace kiki::lite {
inline native::visual_pinball_update::OnProgress vpxProgress(Task &task, bool updating=false) {
    using Progress=native::visual_pinball_update::Progress;
    return [&task,updating](const Progress &p) {
        switch (p.stage) {
        case Progress::Stage::Download:
            task.report(progress::span(3,62,p.bytes,p.totalBytes),strings::downloadingVpx,
                        progress::bytes(p.bytes,p.totalBytes));
            break;
        case Progress::Stage::Verify:
            task.report(63,strings::verifyingVpx,p.filename);
            break;
        case Progress::Stage::Unpack:
            task.report(progress::span(65,updating ? 84 : 94,p.bytes,p.totalBytes),strings::unpackingVpx,
                        progress::files(p.files,p.totalFiles,p.totalBytes ?
                                        progress::bytes(p.bytes,p.totalBytes) : p.filename));
            break;
        case Progress::Stage::Copy:
            task.report(progress::span(85,97,p.files,p.totalFiles),strings::copyingVpx,
                        progress::files(p.files,p.totalFiles,p.filename));
            break;
        }
    };
}
} // namespace kiki::lite
