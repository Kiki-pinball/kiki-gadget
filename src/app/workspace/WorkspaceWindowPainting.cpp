#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

void detachDisplayWindow(Context *context) {
    if (!usesNativeFrame(context->kind) || !context->owner->runtime) return;
    const auto start = GetTickCount64();
    const bool secondary = context->kind == Kind::SecondDisplay;
    context->owner->runtime->detachDisplay(secondary);
    const auto elapsed = GetTickCount64() - start;
    if (elapsed >= 100)
        context->owner->logLine(std::wstring(secondary ? L"TV" : L"ROM") +
            L" display detach elapsed_ms=" + std::to_wstring(elapsed));
}

void paintWorkspaceWindow(Context *context) {
    HWND window = context->window;
    if (!usesNativeFrame(context->kind)) {
        tool_chrome::paintBuffered(
            window, [context](HDC device, const RECT &client) {
                paintTool(context, device, client);
            });
        return;
    }
    // WM_PAINT supplies a new target on exposure, resize or option changes.
    // Normal frame delivery never waits for the UI message queue.
    detachDisplayWindow(context);
    PAINTSTRUCT paint{};
    HDC device = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    const bool visible = client.right > 0 && client.bottom > 0 &&
                         IsWindowVisible(window) && !IsIconic(window);
    const bool ready = visible && device && paintDisplayWindow(context, device, client);
    EndPaint(window, &paint);
    context->nextFrameRetry = visible && !ready ? GetTickCount64() + 100 : 0;
}

}  // namespace kiki::native::workspace
