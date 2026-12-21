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
    releaseRomBackbuffer(context);
    context->romBackbuffer = CreateCompatibleDC(compatibleWith);
    if (!context->romBackbuffer) return false;
    context->romBackbufferBitmap =
        CreateCompatibleBitmap(compatibleWith, width, height);
    if (!context->romBackbufferBitmap) {
        releaseRomBackbuffer(context);
        return false;
    }
    context->romBackbufferDefaultBitmap = SelectObject(
        context->romBackbuffer, context->romBackbufferBitmap);
    if (!context->romBackbufferDefaultBitmap ||
        context->romBackbufferDefaultBitmap == HGDI_ERROR) {
        context->romBackbufferDefaultBitmap = nullptr;
        releaseRomBackbuffer(context);
        return false;
    }
    context->romBackbufferSize = {width, height};
    return true;
}

}  // namespace kiki::native::workspace
