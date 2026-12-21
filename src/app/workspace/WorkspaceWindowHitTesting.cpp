#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

LRESULT workspaceHitTest(Context *context, WPARAM wParam, LPARAM lParam) {
    if (usesNativeFrame(context->kind))
        return DefWindowProcW(context->window, WM_NCHITTEST, wParam, lParam);
    /* Header controls stay clickable; the rest of the header drags. */
    static constexpr std::array<int, 11> kHeaderControls{
        IdWindowPin, IdWindowClose, IdPaletteFps, IdPaletteCollapse, IdPlayfieldLayoutEditor,
        IdPlayfieldReload, IdDeviceAll,
        IdDeviceDrivers, IdDeviceSwitches, IdDeviceLights, IdDeviceMotors};
    return tool_chrome::hitTest(context->window, lParam,
                                kHeaderControls.data(),
                                kHeaderControls.size(),
                                context->kind == Kind::Palette
                                    ? tool_chrome::FramePolicy{true, toolkit_layout::kHeader}
                                    : tool_chrome::kResizableFrame);
}

}  // namespace kiki::native::workspace
