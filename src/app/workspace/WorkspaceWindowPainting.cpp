#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

void paintWorkspaceWindow(Context *context) {
    HWND window = context->window;
    if (!usesNativeFrame(context->kind)) {
        tool_chrome::paintBuffered(
            window, [context](HDC device, const RECT &client) {
                paintTool(context, device, client);
            });
        return;
    }
    PAINTSTRUCT paint{};
    HDC device = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    // Never clear the live DC between frames. A failed allocation or copy
    // leaves the last picture in place and retries on a later workspace tick.
    const bool visible = client.right > 0 && client.bottom > 0;
    FramePaint result = FramePaint::Failed;
    bool presented = false;
    // Choose the surface and paint from the same snapshot, even if a first
    // frame arrives while drawing the loading screen.
    const bool secondary = context->kind == Kind::SecondDisplay;
    auto *runtime = context->owner->runtime;
    const auto frame = !runtime ? nullptr : secondary
        ? runtime->secondaryDisplaySnapshot() : runtime->displaySnapshot();
    auto &buffer = frame ? context->romBackbuffer : context->placeholderBackbuffer;
    if (HDC target = visible ? buffer.acquire(device, client) : nullptr) {
        result = secondary ? paintSecondDisplay(context, target, client, frame)
                           : paintRom(context, target, client, frame);
        if (result != FramePaint::Failed)
            presented = BitBlt(device, 0, 0, client.right, client.bottom,
                               target, 0, 0, SRCCOPY) != FALSE;
        if (presented && frame) context->placeholderBackbuffer.reset();
    }
    EndPaint(window, &paint);
    context->nextFrameRetry = visible && !presented ? GetTickCount64() + 100 : 0;
    if (presented && result == FramePaint::Ready && context->kind == Kind::Rom && context->owner->runtime)
        context->owner->runtime->noteDisplayPainted();
}

}  // namespace kiki::native::workspace
