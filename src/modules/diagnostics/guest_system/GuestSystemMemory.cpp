#include "GuestSystemWindowDetail.h"

#include "platform/windows/dialogs/Notice.h"

#include <algorithm>
#include <cwctype>
#include <iomanip>
#include <sstream>

namespace kiki::native::guest_system {

std::wstring hexadecimal(std::uint64_t value, int width) {
    std::wostringstream stream;
    stream << L"0x" << std::uppercase << std::hex << std::setfill(L'0');
    if (width) stream << std::setw(width);
    stream << value;
    return stream.str();
}

std::wstring controlText(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::vector<wchar_t> value(static_cast<std::size_t>(length) + 1u);
    GetWindowTextW(control, value.data(), static_cast<int>(value.size()));
    return value.data();
}

bool parseUnsigned(const std::wstring &text, std::uint64_t *value) {
    if (!value || text.empty()) return false;
    wchar_t *end = nullptr;
    const unsigned long long parsed = wcstoull(text.c_str(), &end, 0);
    while (end && *end && std::iswspace(*end)) ++end;
    if (!end || end == text.c_str() || *end) return false;
    *value = static_cast<std::uint64_t>(parsed);
    return true;
}

void Window::Impl::selectRegion(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= regions.size()) return;
    const auto &region = regions[static_cast<std::size_t>(index)];
    SetWindowTextW(GetDlgItem(window, IdAddress), hexadecimal(region.base).c_str());
    SetWindowTextW(GetDlgItem(window, IdLength),
                   std::to_wstring(std::min<std::uint64_t>(256u, region.size)).c_str());
}

void Window::Impl::readSelection() {
    std::uint64_t address = 0;
    std::uint64_t length = 0;
    if (!parseUnsigned(controlText(GetDlgItem(window, IdAddress)), &address) ||
        !parseUnsigned(controlText(GetDlgItem(window, IdLength)), &length) ||
        !length || length > 4096u) {
        setStatus(L"Enter an address and a read length from 1 through 4096 bytes.");
        return;
    }
    std::vector<std::uint8_t> bytes;
    std::wstring error;
    if (!session->readGuestMemory(
            address, static_cast<std::size_t>(length), &bytes, &error)) {
        setStatus(error);
        return;
    }
    readAddress = address;
    readBytes = std::move(bytes);
    SetWindowTextW(GetDlgItem(window, IdBytes),
                   guest_memory::formatHexBytes(readBytes).c_str());
    EnableWindow(GetDlgItem(window, IdApply), TRUE);
    setStatus(L"Memory read. Edit the hexadecimal bytes, then Apply. The guest is checked again before the write.");
}

void Window::Impl::applyEdit() {
    std::uint64_t address = 0;
    if (!parseUnsigned(controlText(GetDlgItem(window, IdAddress)), &address) ||
        address != readAddress || readBytes.empty()) {
        setStatus(L"The address changed after the read. Read this range again before applying an edit.");
        return;
    }
    std::vector<std::uint8_t> replacement;
    if (!guest_memory::parseHexBytes(
            controlText(GetDlgItem(window, IdBytes)), &replacement) ||
        replacement.size() != readBytes.size()) {
        setStatus(L"Keep exactly the same number of hexadecimal byte pairs as the last read.");
        return;
    }
    if (replacement == readBytes) {
        setStatus(L"No bytes changed.");
        return;
    }
    const bool overrideProtection = SendMessageW(
        GetDlgItem(window, IdAllowProtected), BM_GETCHECK, 0, 0) == BST_CHECKED;
    const advanced_session::State state = session->state();
    if (state.mode == advanced_session::Mode::AttachedVpx &&
        !remoteMemoryWritesEnabled) {
        if (!state.supports(advanced_session::GuestMemoryWrite)) {
            setStatus(L"This VPX session permits memory viewing but does not permit guarded memory edits.");
            return;
        }
        if (kiki::native::notice::show(
                window,
                L"Enable guarded memory edits for this attached VPX process? Permission lasts only until this connection closes. Every edit still compares the original bytes first.",
                L"Enable memory editing",
                MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            return;
        std::wstring enableError;
        if (!session->enableGuestMemoryWrites(&enableError)) {
            setStatus(enableError);
            return;
        }
        remoteMemoryWritesEnabled = true;
    }
    if (overrideProtection && kiki::native::notice::show(
            window,
            L"This edit may change read-only data or executable code. Kiki will still compare every original byte and invalidate translated code before the guest resumes. Continue?",
            L"Apply protected memory edit",
            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    std::uint64_t observedGeneration = 0;
    std::wstring error;
    if (!session->compareAndWriteGuestMemory(
            address, readBytes, replacement, topologyGeneration,
            overrideProtection, &observedGeneration, &error)) {
        setStatus(error);
        return;
    }
    undoJournal.remember({address, topologyGeneration, readBytes,
                          replacement, overrideProtection});
    readBytes = std::move(replacement);
    SetWindowTextW(GetDlgItem(window, IdBytes),
                   guest_memory::formatHexBytes(readBytes).c_str());
    EnableWindow(GetDlgItem(window, IdUndo), TRUE);
    setStatus(L"Edit applied. Undo remains guarded and will stop if the guest changes these bytes.");
}

void Window::Impl::undoLastEdit() {
    const guest_memory::AppliedEdit *entry = undoJournal.last();
    if (!entry) return;
    std::uint64_t observedGeneration = 0;
    std::wstring error;
    if (!session->compareAndWriteGuestMemory(
            entry->address, entry->after, entry->before,
            entry->topologyGeneration, entry->usedProtectionOverride,
            &observedGeneration, &error)) {
        setStatus(L"Undo stopped safely. " + error);
        return;
    }
    readAddress = entry->address;
    readBytes = entry->before;
    undoJournal.forgetLast();
    SetWindowTextW(GetDlgItem(window, IdAddress), hexadecimal(readAddress).c_str());
    SetWindowTextW(GetDlgItem(window, IdLength),
                   std::to_wstring(readBytes.size()).c_str());
    SetWindowTextW(GetDlgItem(window, IdBytes),
                   guest_memory::formatHexBytes(readBytes).c_str());
    EnableWindow(GetDlgItem(window, IdUndo), !undoJournal.empty());
    setStatus(L"The last guarded memory edit was undone.");
}

}  // namespace kiki::native::guest_system
