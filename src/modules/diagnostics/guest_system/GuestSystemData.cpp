#include "GuestSystemWindowDetail.h"
#include "ListViewport.h"

#include "modules/workspace/shell/ToolWindowChrome.h"

#include <commctrl.h>

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace kiki::native::guest_system {
namespace {

std::wstring byteCount(std::uint64_t value) {
    std::wostringstream stream;
    if (value >= 1024u * 1024u)
        stream << std::fixed << std::setprecision(1)
               << static_cast<double>(value) / (1024.0 * 1024.0) << L" MiB";
    else if (value >= 1024u)
        stream << std::fixed << std::setprecision(1)
               << static_cast<double>(value) / 1024.0 << L" KiB";
    else
        stream << value << L" B";
    return stream.str();
}

std::wstring protectionText(std::uint32_t protection) {
    std::wstring text;
    text += protection & KIKI_GUEST_MEMORY_PROTECTION_READ ? L'R' : L'-';
    text += protection & KIKI_GUEST_MEMORY_PROTECTION_WRITE ? L'W' : L'-';
    text += protection & KIKI_GUEST_MEMORY_PROTECTION_EXECUTE ? L'X' : L'-';
    return text;
}

std::wstring regionKind(std::uint32_t kind) {
    switch (kind) {
        case KIKI_GUEST_MEMORY_REGION_IMAGE: return L"Image";
        case KIKI_GUEST_MEMORY_REGION_INTERPRETER: return L"Interpreter";
        case KIKI_GUEST_MEMORY_REGION_STACK: return L"Stack";
        case KIKI_GUEST_MEMORY_REGION_HEAP: return L"Heap";
        case KIKI_GUEST_MEMORY_REGION_MMAP: return L"Mapping";
        case KIKI_GUEST_MEMORY_REGION_RUNTIME: return L"Runtime";
        default: return L"Unknown";
    }
}

bool sameThreads(const std::vector<RuntimeGuestThread> &left,
                 const std::vector<RuntimeGuestThread> &right) {
    if (left.size() != right.size()) return false;
    for (std::size_t index = 0; index < left.size(); ++index) {
        const auto &a = left[index];
        const auto &b = right[index];
        if (a.tid != b.tid || a.name != b.name || a.state != b.state ||
            a.waitReason != b.waitReason || a.programCounter != b.programCounter ||
            a.syscallCount != b.syscallCount)
            return false;
    }
    return true;
}

void setListText(HWND list, int row, int column, const std::wstring &text) {
    ListView_SetItemText(list, row, column,
                         const_cast<wchar_t *>(text.c_str()));
}

}  // namespace

void Window::Impl::setStatus(const std::wstring &text) const {
    /* The refresh timer repeats the same status every tick; rewriting an
     * unchanged label makes it blink. */
    if (window)
        tool_chrome::setTextIfChanged(GetDlgItem(window, IdStatus),
                                      text.c_str());
}

void Window::Impl::clearSessionState() {
    topologyGeneration = 0;
    readAddress = 0;
    readBytes.clear();
    regions.clear();
    threads.clear();
    undoJournal.clear();
    remoteMemoryWritesEnabled = false;
    if (!window) return;
    ListView_DeleteAllItems(GetDlgItem(window, IdProcesses));
    ListView_DeleteAllItems(GetDlgItem(window, IdRegions));
    SetWindowTextW(GetDlgItem(window, IdBytes), L"");
    EnableWindow(GetDlgItem(window, IdApply), FALSE);
    EnableWindow(GetDlgItem(window, IdUndo), FALSE);
}

void Window::Impl::populateThreads(std::vector<RuntimeGuestThread> next) {
    if (sameThreads(threads, next)) return;
    threads = std::move(next);
    HWND list = GetDlgItem(window, IdProcesses);
    const ListViewport viewport(list);
    updatingLists = true;
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list);
    for (std::size_t index = 0; index < threads.size(); ++index) {
        const auto &thread = threads[index];
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.lParam = static_cast<LPARAM>(thread.tid);
        item.iItem = static_cast<int>(index);
        item.pszText = const_cast<wchar_t *>(L"Kiki guest");
        const int row = ListView_InsertItem(list, &item);
        setListText(list, row, 1, std::to_wstring(thread.tid));
        setListText(list, row, 2, thread.name.empty() ? L"(unnamed)" : thread.name);
        setListText(list, row, 3, thread.state);
        setListText(list, row, 4, thread.waitReason);
        setListText(list, row, 5, hexadecimal(thread.programCounter));
        setListText(list, row, 6, std::to_wstring(thread.syscallCount));
    }
    viewport.restore();
    updatingLists = false;
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(list, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE);
}

void Window::Impl::populateRegions(std::vector<RuntimeGuestMemoryRegion> next,
                                   std::uint64_t generation) {
    if (topologyGeneration == generation && regions.size() == next.size()) return;
    const bool changed = (topologyGeneration || !readBytes.empty()) &&
                         topologyGeneration != generation;
    topologyGeneration = generation;
    regions = std::move(next);
    HWND list = GetDlgItem(window, IdRegions);
    const ListViewport viewport(list);
    updatingLists = true;
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list);
    for (std::size_t index = 0; index < regions.size(); ++index) {
        const auto &region = regions[index];
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.lParam = static_cast<LPARAM>(region.base);
        item.iItem = static_cast<int>(index);
        const std::wstring base = hexadecimal(region.base);
        item.pszText = const_cast<wchar_t *>(base.c_str());
        const int row = ListView_InsertItem(list, &item);
        setListText(list, row, 1, hexadecimal(region.base + region.size));
        setListText(list, row, 2, byteCount(region.size));
        setListText(list, row, 3, protectionText(region.protection));
        setListText(list, row, 4, regionKind(region.kind));
        setListText(list, row, 5, region.name);
    }
    viewport.restore();
    updatingLists = false;
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(list, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE);
    if (changed) {
        readBytes.clear();
        undoJournal.clear();
        SetWindowTextW(GetDlgItem(window, IdBytes), L"");
        EnableWindow(GetDlgItem(window, IdApply), FALSE);
        EnableWindow(GetDlgItem(window, IdUndo), FALSE);
        setStatus(L"The guest address map changed. Read memory again before editing.");
    }
}

void Window::Impl::refreshData(bool forceRegions) {
    if (!window || !session || (!forceRegions && IsIconic(window))) return;
    const auto state = session->diagnosticState(remote::DiagnosticView::Guest);
    if (state.mode != observedMode || state.generation != observedSessionId) {
        if (observedMode == advanced_session::Mode::AttachedVpx)
            session->invalidateDiagnostic(remote::DiagnosticView::Guest);
        clearSessionState();
        observedMode = state.mode;
        observedSessionId = state.generation;
        undoJournal.resetWhenSessionChanges(observedSessionId);
        nextLocalPoll = 0;
    }
    if (state.mode == advanced_session::Mode::None) {
        setStatus(L"Start a local ROM or attach to a managed VPX session, then return here to inspect its guest process.");
        return;
    }
    if (!state.supported) {
        setStatus(L"This session does not advertise Guest System inspection. Install the latest matched runtime and plugin.");
        return;
    }

    remote::DiagnosticData data;
    if (state.mode == advanced_session::Mode::AttachedVpx) {
        auto poll = session->pollDiagnostic(remote::DiagnosticView::Guest,
                                            state.generation, 0, forceRegions);
        if (poll.status == remote::DiagnosticPoll::Status::Unavailable)
            setStatus(L"Guest System inspection is unavailable on this VPX connection.");
        else if (poll.status == remote::DiagnosticPoll::Status::Reset)
            setStatus(L"Reading the VPX guest threads and memory map...");
        if (!poll.data) return;
        data = std::move(*poll.data);
    } else {
        // Both the workspace and this panel have timers. Local reads stay on
        // the owning UI thread and must never fall through to a remote RPC.
        const auto now = GetTickCount64();
        if (!forceRegions && now < nextLocalPoll) return;
        auto *local = session->localRuntime();
        if (!local || local->sessionId() != state.generation) return;
        nextLocalPoll = now + kRefreshMilliseconds;
        data.threadsReady = local->guestThreads(&data.threads, &data.error);
        std::wstring mapError;
        data.regionsReady = local->guestMemoryRegions(&data.regions, &data.topology, &mapError);
        if (!data.regionsReady) data.error = mapError.empty() ? L"The guest memory map is unavailable." : mapError;
    }
    if (data.threadsReady) populateThreads(std::move(data.threads));
    const bool mapChanged = data.regionsReady && (topologyGeneration || !readBytes.empty()) &&
                            topologyGeneration != data.topology;
    if (data.regionsReady) populateRegions(std::move(data.regions), data.topology);
    if (!data.error.empty()) setStatus(data.error);
    else if (!mapChanged && readBytes.empty())
        setStatus(L"Choose a memory region, select a bounded range, and read it. Edits are compare-checked before they are applied.");
}

}  // namespace kiki::native::guest_system
