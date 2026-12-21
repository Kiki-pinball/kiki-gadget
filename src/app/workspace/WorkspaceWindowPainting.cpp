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
    // The ROM window and the second-display window share the same double-
    // buffered, whole-client paint path; only the frame source differs.
    const bool buffered = ensureRomBackbuffer(context, device, client);
    HDC target = buffered ? context->romBackbuffer : device;
    const bool framePainted = context->kind == Kind::SecondDisplay
        ? paintSecondDisplay(context, target, client)
        : paintRom(context, target, client);
    if (buffered)
        BitBlt(device, 0, 0, client.right, client.bottom,
               context->romBackbuffer, 0, 0, SRCCOPY);
    EndPaint(window, &paint);
    // The draw-rate counter tracks the ROM window's primary display only.
    if (framePainted && context->kind == Kind::Rom && context->owner->runtime)
        context->owner->runtime->noteDisplayPainted();
}

}  // namespace kiki::native::workspace
