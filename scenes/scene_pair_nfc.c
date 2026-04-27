#include "../flipclub.h"

#include <furi.h>

#define TAG "flipclub"

// Worker-thread callbacks: stash the result on the app and bounce a custom
// event back to the GUI thread. NEVER call view_dispatcher_switch_to_view
// from here.
static void on_paired_thunk(const PairResult* result, void* ctx) {
    FlipClubApp* app = ctx;
    app->pair_result = *result;
    view_dispatcher_send_custom_event(app->view_dispatcher, FlipClubCustomEventPaired);
}

static void on_pair_error_thunk(const char* msg, void* ctx) {
    FlipClubApp* app = ctx;
    FURI_LOG_W(TAG, "pair error: %s", msg ? msg : "(null)");
    view_dispatcher_send_custom_event(app->view_dispatcher, FlipClubCustomEventPairError);
}

// Popup auto-dismiss → bounce a back event so we navigate home from on_event.
static void popup_dismiss_cb(void* context) {
    FlipClubApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, FlipClubCustomEventBack);
}

static void widget_button_cb(GuiButtonType type, InputType itype, void* context) {
    FlipClubApp* app = context;
    if(itype != InputTypeShort) return;
    if(type == GuiButtonTypeLeft) {
        if(!pairing_start(app->pairing, PairRoleHost, on_paired_thunk, on_pair_error_thunk, app)) {
            on_pair_error_thunk("NFC unavailable", app);
        }
    } else if(type == GuiButtonTypeRight) {
        if(!pairing_start(app->pairing, PairRoleJoiner, on_paired_thunk, on_pair_error_thunk, app)) {
            on_pair_error_thunk("NFC unavailable", app);
        }
    }
}

void scene_pair_nfc_on_enter(void* context) {
    FlipClubApp* app = context;
    Widget* w = app->widget;

    widget_reset(w);
    widget_add_string_multiline_element(
        w, 64, 8, AlignCenter, AlignTop, FontPrimary,
        "Tap Flippers");
    widget_add_string_multiline_element(
        w, 64, 28, AlignCenter, AlignTop, FontSecondary,
        "LEFT = Host\nRIGHT = Join");
    widget_add_button_element(w, GuiButtonTypeLeft,  "Host", widget_button_cb, app);
    widget_add_button_element(w, GuiButtonTypeRight, "Join", widget_button_cb, app);

    // Widget module is shared; switch to the canonical widget view ID.
    view_dispatcher_switch_to_view(app->view_dispatcher, FlipClubViewTrade);
}

bool scene_pair_nfc_on_event(void* context, SceneManagerEvent event) {
    FlipClubApp* app = context;
    if(event.type != SceneManagerEventTypeCustom) return false;

    switch(event.event) {
    case FlipClubCustomEventPaired:
        pairing_stop(app->pairing);
        scene_manager_next_scene(app->scene_manager, FlipClubSceneBattle);
        return true;
    case FlipClubCustomEventPairError:
        pairing_stop(app->pairing);
        // Show popup; popup auto-dismiss timer fires its own callback that we
        // map to FlipClubCustomEventBack via the popup's set_callback. Without
        // an immediate switch_to_previous, the popup actually gets to render.
        popup_reset(app->popup);
        popup_set_header(app->popup, "Pair failed", 64, 12, AlignCenter, AlignTop);
        popup_set_text(app->popup, "Try again later", 64, 32, AlignCenter, AlignTop);
        popup_set_timeout(app->popup, 1500);
        popup_set_callback(app->popup, popup_dismiss_cb);
        popup_set_context(app->popup, app);
        popup_enable_timeout(app->popup);
        view_dispatcher_switch_to_view(app->view_dispatcher, FlipClubViewPopup);
        return true;
    case FlipClubCustomEventBack:
        scene_manager_search_and_switch_to_previous_scene(
            app->scene_manager, FlipClubSceneMainMenu);
        return true;
    default:
        return false;
    }
}

void scene_pair_nfc_on_exit(void* context) {
    FlipClubApp* app = context;
    pairing_stop(app->pairing);
    widget_reset(app->widget);
}
