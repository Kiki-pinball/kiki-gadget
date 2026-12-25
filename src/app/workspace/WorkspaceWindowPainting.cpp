#include "WorkspaceWindowOperations.h"
#include "app/UiStageTiming.h"

namespace kiki::native::workspace {

void detachDisplayWindow(Context *context) {
    if (!usesNativeFrame(context->kind) || !context->owner->runtime) return;
    UiStageTiming timing(context->owner->log, context->owner->launchSettings);
    const bool secondary = context->kind == Kind::SecondDisplay;
    context->owner->runtime->detachDisplay(secondary);
    timing.mark(secondary ? L"tv-detach" : L"rom-detach");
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
