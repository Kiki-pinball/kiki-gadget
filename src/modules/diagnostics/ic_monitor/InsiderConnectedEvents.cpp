#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "InsiderConnectedWindowDetail.h"
#include "InsiderConnectedCapture.h"

#include <commctrl.h>

#include <algorithm>
#include <iomanip>
#include <limits>
#include <sstream>

namespace kiki::native::insider_connected {
namespace {

void setListText(HWND list, int row, int column, const std::wstring &text) {
    ListView_SetItemText(
        list, row, column, const_cast<wchar_t *>(text.c_str()));
}

std::wstring elapsedText(std::uint64_t microseconds) {
    std::wostringstream stream;
    stream << std::fixed << std::setprecision(3)
           << static_cast<double>(microseconds) / 1000000.0 << L" s";
    return stream.str();
}

}  // namespace

void Monitor::Impl::clearView() {
    if (session) session->invalidateDiagnostic(remote::DiagnosticView::Insider);
    feed.clear();
    if (!window) return;
    ListView_DeleteAllItems(GetDlgItem(window, IdEvents));
    SetWindowTextW(GetDlgItem(window, IdDetail), L"");
    setStatus(
        L"The local view was cleared. Runtime traffic was not modified.");
}

void Monitor::Impl::exportCapture() {
    const std::vector<RuntimeIcEvent> &events = feed.events();
    if (!paths || events.empty()) {
        setStatus(L"There is no Insider Connected traffic to export.");
        return;
    }
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t name[96]{};
    swprintf_s(
        name, L"insider-connected-%04u%02u%02u-%02u%02u%02u-%lu.jsonl",
        time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute,
        time.wSecond, GetCurrentProcessId());
    const std::wstring destination = joinPath(paths->logDirectory, name);
    const std::string encoded = encodeCaptureJsonl(events);
    HANDLE file = CreateFileW(
        destination.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        setStatus(L"Could not create the IC capture: " +
                  windowsError(GetLastError()));
        return;
    }
    bool complete = true;
    std::size_t offset = 0;
    while (offset < encoded.size()) {
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(
            encoded.size() - offset,
            static_cast<std::size_t>(std::numeric_limits<DWORD>::max())));
        DWORD written = 0;
        if (!WriteFile(file, encoded.data() + offset, chunk, &written,
                       nullptr) || written != chunk) {
            complete = false;
            break;
        }
        offset += written;
    }
    if (complete) complete = FlushFileBuffers(file) != FALSE;
    const DWORD failure = complete ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (!complete) {
        DeleteFileW(destination.c_str());
        setStatus(L"Could not finish the IC capture: " +
                  windowsError(failure));
        return;
    }
    const bool truncated = std::any_of(
        events.begin(), events.end(),
        [](const RuntimeIcEvent &event) { return event.truncated; });
    setStatus(
        L"Exported full request/response bodies to " + destination +
        (truncated
             ? L". At least one runtime preview was truncated; do not use it to derive catch semantics."
             : L". Review private account identifiers before sharing."));
}

void Monitor::Impl::appendRows(const std::vector<RuntimeIcEvent> &next) {
    /* Polling lands here every tick; touching the list without new rows
     * would repaint it for nothing and flicker. */
    if (next.empty()) return;
    HWND list = GetDlgItem(window, IdEvents);
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    for (const RuntimeIcEvent &event : next) {
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = ListView_GetItemCount(list);
        const std::wstring elapsed = elapsedText(event.uptimeMicroseconds);
        item.pszText = const_cast<wchar_t *>(elapsed.c_str());
        const int row = ListView_InsertItem(list, &item);
        setListText(list, row, 1, event.outgoing ? L"OUT" : L"IN");
        setListText(list, row, 2, event.method);
        setListText(list, row, 3,
                    event.httpStatus ? std::to_wstring(event.httpStatus)
                                     : L"");
        setListText(list, row, 4, event.url);
    }
    for (std::size_t evicted = feed.append(next); evicted > 0; --evicted)
        ListView_DeleteItem(list, 0);
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(list, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE);
    if (!next.empty())
        ListView_EnsureVisible(list, ListView_GetItemCount(list) - 1, FALSE);
}

void Monitor::Impl::showDetail(int index) const {
    const RuntimeIcEvent *event = feed.at(index);
    if (!event) return;
    std::wstring text = event->outgoing ? L"REQUEST" : L"RESPONSE";
    text += L"  #" + std::to_wstring(event->sequence) + L"\r\n";
    text += event->method + L" " + event->url + L"\r\n";
    if (event->httpStatus)
        text += L"HTTP " + std::to_wstring(event->httpStatus) + L"\r\n";
    if (!event->contentType.empty())
        text += L"Content-Type: " + event->contentType + L"\r\n";
    text += L"Body bytes: " + std::to_wstring(event->bodyBytes);
    if (event->truncated) text += L" (preview truncated)";
    text += L"\r\n\r\n" + event->body;
    SetWindowTextW(GetDlgItem(window, IdDetail), text.c_str());
}

void Monitor::Impl::refreshData(bool force) {
    if (!window || !session || (!force && IsIconic(window))) return;
    applyTheme();
    const auto state = session->diagnosticState(remote::DiagnosticView::Insider);
    const bool modeChanged = state.mode != observedMode;
    if (modeChanged) {
        if (observedMode == advanced_session::Mode::AttachedVpx)
            session->invalidateDiagnostic(remote::DiagnosticView::Insider);
        observedMode = state.mode;
        feed = {};
    }
    if (feed.observeSession(state.generation) || modeChanged) {
        ListView_DeleteAllItems(GetDlgItem(window, IdEvents));
        SetWindowTextW(GetDlgItem(window, IdDetail), L"");
    }
    if (state.mode == advanced_session::Mode::None) {
        setStatus(L"Start a local ROM or attach to a managed VPX session to observe Insider Connected traffic.");
        return;
    }
    if (!state.supported) {
        setStatus(L"This session does not advertise the native Insider Connected event stream.");
        return;
    }
    remote::DiagnosticData data;
    const auto after = feed.cursor();
    if (state.mode == advanced_session::Mode::AttachedVpx) {
        auto poll = session->pollDiagnostic(remote::DiagnosticView::Insider,
                                            state.generation, after, force);
        if (poll.status == remote::DiagnosticPoll::Status::Unavailable)
            setStatus(L"IC monitoring is unavailable on this VPX connection.");
        else if (poll.status == remote::DiagnosticPoll::Status::Reset)
            setStatus(L"Reading Insider Connected traffic from VPX...");
        if (!poll.data) return;
        data = std::move(*poll.data);
        if (!data.error.empty()) {
            setStatus(data.error);
            return;
        }
    } else {
        auto *local = session->localRuntime();
        if (!local || local->sessionId() != state.generation) return;
        if (!local->insiderConnectedEvents(after, &data.events, &data.latest,
                                            &data.droppedBefore, &data.error)) {
            setStatus(data.error);
            return;
        }
    }
    if (feed.rolledOut(data.droppedBefore))
        setStatus(L"Older IC traffic rolled out of the runtime's bounded buffer. New traffic remains available.");
    else if (data.events.empty())
        setStatus(L"Waiting for Insider Connected traffic. Account data remains local to this session.");
    else
        setStatus(L"Added " + std::to_wstring(data.events.size()) +
                  L" request/response record(s). Select one to inspect its body.");
    appendRows(data.events);
    feed.advance(data.latest);
}

}  // namespace kiki::native::insider_connected
