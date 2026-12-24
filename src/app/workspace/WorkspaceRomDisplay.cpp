#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

void releaseRomBackbuffer(Context *context) {
    if (!context) return;
    context->romBackbuffer.reset();
    context->placeholderBackbuffer.reset();
}

void RomBackbuffer::reset() {
    if (!dc) return;
    SelectObject(dc, previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
    dc = nullptr;
    bitmap = nullptr;
    previous = nullptr;
    size = {};
}

HDC RomBackbuffer::acquire(HDC compatibleWith, const RECT &client) {
    if (!compatibleWith) return nullptr;
    const LONG width = std::max<LONG>(1, client.right - client.left);
    const LONG height = std::max<LONG>(1, client.bottom - client.top);
    if (dc && size.cx == width && size.cy == height) return dc;
    // Prepare the replacement before releasing the last usable surface.
    HDC next = CreateCompatibleDC(compatibleWith);
    if (!next) return nullptr;
    HBITMAP nextBitmap = CreateCompatibleBitmap(compatibleWith, width, height);
    if (!nextBitmap) {
        DeleteDC(next);
        return nullptr;
    }
    HGDIOBJ original = SelectObject(next, nextBitmap);
    if (!original || original == HGDI_ERROR) {
        DeleteObject(nextBitmap);
        DeleteDC(next);
        return nullptr;
    }
    reset();
    dc = next;
    bitmap = nextBitmap;
    previous = original;
    size = {width, height};
    return dc;
}

}  // namespace kiki::native::workspace
