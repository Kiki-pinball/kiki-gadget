#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace kiki::gadget_app::runtime_selection_detail {

enum class AttemptOutcome {
    Selected,
    Cancelled,
    Failed,
};

inline AttemptOutcome classicFileOutcome(bool selected,
                                         DWORD extendedError) {
    if (selected) return AttemptOutcome::Selected;
    return extendedError == 0 ? AttemptOutcome::Cancelled
                              : AttemptOutcome::Failed;
}

inline AttemptOutcome modernDialogOutcome(HRESULT result) {
    if (SUCCEEDED(result)) return AttemptOutcome::Selected;
    return result == HRESULT_FROM_WIN32(ERROR_CANCELLED)
               ? AttemptOutcome::Cancelled
               : AttemptOutcome::Failed;
}

}  // namespace kiki::gadget_app::runtime_selection_detail
