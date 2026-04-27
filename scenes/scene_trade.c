#include "../flipclub.h"

#include <furi.h>

#define TAG "flipclub"

// STUB: NFC payload-carrying trade is not yet wired up — the pairing module
// only exchanges session params, not arbitrary bytes. v1 shows a TODO popup
// and bounces back to main menu. Re-enable when pairing learns to carry an
// optional PetSnapshot blob (magic byte 0xFD per design).

void scene_trade_on_enter(void* context) {
    FlipClubApp* app = context;
    Widget* w = app->widget;
    widget_reset(w);
    widget_add_string_multiline_element(
        w, 64, 16, AlignCenter, AlignTop, FontPrimary,
        "Trade");
    widget_add_string_multiline_element(
        w, 64, 36, AlignCenter, AlignTop, FontSecondary,
        "Not yet implemented\nin v1.");
    view_dispatcher_switch_to_view(app->view_dispatcher, FlipClubViewTrade);
}

bool scene_trade_on_event(void* context, SceneManagerEvent event) {
    UNUSED(context);
    UNUSED(event);
    return false;
}

void scene_trade_on_exit(void* context) {
    FlipClubApp* app = context;
    widget_reset(app->widget);
}
