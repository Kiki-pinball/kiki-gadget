#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

void releaseRomBackbuffer(Context *context) {
    if (!context) return;
    if (context->romBackbuffer && context->romBackbufferDefaultBitmap)
        SelectObject(context->romBackbuffer,
                     context->romBackbufferDefaultBitmap);
    if (context->romBackbufferBitmap)
        DeleteObject(context->romBackbufferBitmap);
    if (context->romBackbuffer) DeleteDC(context->romBackbuffer);
    context->romBackbuffer = nullptr;
    context->romBackbufferBitmap = nullptr;
    context->romBackbufferDefaultBitmap = nullptr;
    context->romBackbufferSize = {};
}

bool ensureRomBackbuffer(Context *context, HDC compatibleWith,
                         const RECT &client) {
    if (!context || !compatibleWith) return false;
    const LONG width = std::max<LONG>(1, client.right - client.left);
    const LONG height = std::max<LONG>(1, client.bottom - client.top);
    if (context->romBackbuffer &&
        context->romBackbufferSize.cx == width &&
        context->romBackbufferSize.cy == height)
        return true;
    // Prepare the replacement before releasing the last usable surface.
    HDC next = CreateCompatibleDC(compatibleWith);
    if (!next) return false;
    HBITMAP bitmap = CreateCompatibleBitmap(compatibleWith, width, height);
    if (!bitmap) {
        DeleteDC(next);
        return false;
    }
    HGDIOBJ previous = SelectObject(next, bitmap);
    if (!previous || previous == HGDI_ERROR) {
        DeleteObject(bitmap);
        DeleteDC(next);
        return false;
    }
    releaseRomBackbuffer(context);
    context->romBackbuffer = next;
    context->romBackbufferBitmap = bitmap;
    context->romBackbufferDefaultBitmap = previous;
    context->romBackbufferSize = {width, height};
    return true;
}

}  // namespace kiki::native::workspace
