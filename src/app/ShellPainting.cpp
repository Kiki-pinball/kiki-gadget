#include "ShellPaintingDetail.h"
#include "platform/windows/style/Style.h"
#include "LaunchpadIcon.h"

namespace ui_style = kiki::native::ui_style;

namespace kiki::gadget_app {

void releaseRenderTarget(AppState *state) {
    state->headerIcon.Reset();
    if (state->renderTarget) {
        state->renderTarget->Release();
        state->renderTarget = nullptr;
    }
}

void paintShell(AppState *state) {
    PAINTSTRUCT paint{};
    BeginPaint(state->window, &paint);
    RECT client{};
    GetClientRect(state->window, &client);
    if (!state->d2dFactory)
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                          &state->d2dFactory);
    if (!state->writeFactory)
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
                            __uuidof(IDWriteFactory),
                            reinterpret_cast<IUnknown **>(&state->writeFactory));
    if (state->d2dFactory && !state->renderTarget) {
        const D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties();
        const D2D1_HWND_RENDER_TARGET_PROPERTIES windowProperties =
            D2D1::HwndRenderTargetProperties(
                state->window, D2D1::SizeU(std::max(1L, client.right),
                                           std::max(1L, client.bottom)));
        state->d2dFactory->CreateHwndRenderTarget(
            properties, windowProperties, &state->renderTarget);
        if (state->renderTarget) {
            state->renderTarget->SetDpi(96.0f, 96.0f);
            state->headerIcon = launchpadIcon(*state->renderTarget, GetModuleHandleW(nullptr),
                                              dpiPixels(state->dpi, headerIconSize));
        }
    }
    if (state->renderTarget && state->writeFactory) {
        const bool highContrast = highContrastEnabled();
        const float scale = static_cast<float>(state->dpi) / 96.0f;
        const float logicalWidth = static_cast<float>(client.right) / scale;
        const float logicalHeight = static_cast<float>(client.bottom) / scale;
        auto colors = launchpadColors(state);
        if (highContrast) {
            colors.top = colors.bottom = colors.well = GetSysColor(COLOR_WINDOW);
            colors.line = colors.text = GetSysColor(COLOR_WINDOWTEXT);
            colors.muted = GetSysColor(COLOR_GRAYTEXT);
        }
        state->renderTarget->BeginDraw();
        state->renderTarget->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
        ui_style::Surface2D surface(*state->renderTarget, *state->writeFactory);
        ShellPaintContext shell{state, surface, colors, logicalWidth, logicalHeight};
        paintLaunchpadShell(&shell);
        if (state->renderTarget->EndDraw() == D2DERR_RECREATE_TARGET)
            releaseRenderTarget(state);
    }
    EndPaint(state->window, &paint);
}

}  // namespace kiki::gadget_app
