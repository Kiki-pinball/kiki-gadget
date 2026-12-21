#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

void paintTool(Context *context, HDC device, const RECT &client) {
    paintToolChrome(context, device, client);
    if (context->kind == Kind::Palette) return;
    if (context->kind == Kind::Switches && context->showingSwitchPlayfield) {
        paintSimplePlayfieldOverlay(context, device, client);
        return;
    }
    if (context->kind == Kind::Switches) {
        paintSwitchToolWell(context, device, client);
        return;
    }
    const remote::Snapshot remoteState = context->owner->remoteSession
        ? context->owner->remoteSession->snapshot() : remote::Snapshot{};
    if (context->kind == Kind::Lights || context->kind == Kind::Topper ||
        context->kind == Kind::Expression) {
        paintLights(context, device, client, remoteState);
        return;
    }
    if (context->kind == Kind::Mechanisms) {
        paintSimplePlayfieldOverlay(context, device, client);
        return;
    }
    if (context->kind == Kind::Charts) {
        paintCharts(context, device, client);
        return;
    }
    if (context->kind == Kind::Devices || context->kind == Kind::Playtests)
        return;
    paintRemoteSummary(context, device, client, remoteState);
}

}  // namespace kiki::native::workspace
