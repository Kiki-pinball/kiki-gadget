#include "WorkspaceWindowOperations.h"
#include "modules/workspace/presentation/LightView.h"

namespace kiki::native::workspace {

bool handleWorkspacePointerDown(Context *context, LPARAM lParam) {
    HWND window = context->window;
    if (((context->kind == Kind::Switches &&
          context->showingSwitchPlayfield) ||
         context->kind == Kind::Mechanisms)) {
        const RECT canvas = playfieldCanvas(context);
        const int width = std::max<LONG>(1, canvas.right - canvas.left);
        const int height = std::max<LONG>(1, canvas.bottom - canvas.top);
        const int mouseX = GET_X_LPARAM(lParam);
        const int mouseY = GET_Y_LPARAM(lParam);
        double bestDistance = 1e30;
        std::wstring best;
        const auto consider = [&](const std::wstring &key,
                                  const auto &positions) {
            auto found = positions.find(key);
            if (key.empty() || found == positions.end()) return;
            const auto point = found->second;
            const double dx = mouseX - (canvas.left + point.x * width);
            const double dy = mouseY - (canvas.top + point.y * height);
            const double distance = dx * dx + dy * dy;
            if (distance < bestDistance) {
                bestDistance = distance;
                best = key;
            }
        };
        if (context->kind == Kind::Switches) {
            for (size_t index = 0; index < context->switchRows.size(); ++index)
                consider(upper(context->switchRows[index].manualId),
                         context->playfieldLayout.switches);
        } else {
            for (size_t index = 0; index < context->deviceRows.size(); ++index) {
                const auto &state = context->deviceRows[index];
                consider(markerKey(state),
                         *mechanismPositions(context, state));
            }
        }
        const double radius = scaled(window, 20);
        if (!best.empty() && bestDistance <= radius * radius) {
            context->selectedMarker = best;
            InvalidateRect(window, nullptr, FALSE);
        } else {
            context->selectedMarker.clear();
            InvalidateRect(window, nullptr, FALSE);
        }
        return true;
    }
    if (context->kind == Kind::Expression && context->owner->expressionPanel) {
        context->selectedPixel = light_view::expressionHit(playfieldCanvas(context),
            *context->owner->expressionPanel, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        InvalidateRect(window, nullptr, FALSE);
        return true;
    }
    if (context->kind == Kind::Lights) {
        const std::vector<remote::DeviceState> &lamps =
            context->lampRows;
        const RECT canvas = playfieldCanvas(context);
        const int width = std::max<LONG>(1, canvas.right - canvas.left);
        const int height = std::max<LONG>(1, canvas.bottom - canvas.top);
        const int mouseX = GET_X_LPARAM(lParam);
        const int mouseY = GET_Y_LPARAM(lParam);
        double bestDistance = 1e30;
        std::wstring best;
        for (size_t index = 0; index < lamps.size(); ++index) {
            const std::wstring key = markerKey(lamps[index]);
            const auto found = context->playfieldLayout.lamps.find(key);
            if (key.empty() || found == context->playfieldLayout.lamps.end()) continue;
            const auto point = found->second;
            const double dx = mouseX - (canvas.left + point.x * width);
            const double dy = mouseY - (canvas.top + point.y * height);
            const double distance = dx * dx + dy * dy;
            if (distance < bestDistance) {
                bestDistance = distance;
                best = key;
            }
        }
        const double radius = scaled(window, 20);
        if (!best.empty() && bestDistance <= radius * radius) {
            context->selectedMarker = best;
            InvalidateRect(window, nullptr, FALSE);
        } else {
            context->selectedMarker.clear();
            InvalidateRect(window, nullptr, FALSE);
        }
        return true;
    }
    return false;
}

}  // namespace kiki::native::workspace
