#include "../flipclub.h"

#include <furi.h>

#define TAG "flipclub"

// Custom event base for "card N selected" — high enough to not collide with
// FlipClubCustomEvent values (those start at 0x100).
#define COLLECTION_EVENT_CARD_BASE 0x300u

static void collection_item_cb(void* context, uint32_t index) {
    FlipClubApp* app = context;
    view_dispatcher_send_custom_event(
        app->view_dispatcher, COLLECTION_EVENT_CARD_BASE + index);
}

void scene_collection_on_enter(void* context) {
    FlipClubApp* app = context;
    Submenu* m = app->submenu;
    submenu_reset(m);
    submenu_set_header(m, "Collection");

    uint64_t bitmap = ((uint64_t)app->save.cards_owned_bitmap_hi << 32) |
                      (uint64_t)app->save.cards_owned_bitmap_lo;

    bool any = false;
    char label[16];
    for(uint8_t i = 0; i < 64; i++) {
        if(bitmap & ((uint64_t)1 << i)) {
            snprintf(label, sizeof(label), "Card #%u", (unsigned)i);
            submenu_add_item(m, label, i, collection_item_cb, app);
            any = true;
        }
    }
    if(!any) {
        submenu_add_item(m, "(empty - trade!)", 0xFF, collection_item_cb, app);
    }

    // Submenu module is shared; switch to the canonical submenu view ID.
    view_dispatcher_switch_to_view(app->view_dispatcher, FlipClubViewMainMenu);
}

bool scene_collection_on_event(void* context, SceneManagerEvent event) {
    FlipClubApp* app = context;
    if(event.type != SceneManagerEventTypeCustom) return false;
    if(event.event < COLLECTION_EVENT_CARD_BASE) return false;

    uint32_t card_idx = event.event - COLLECTION_EVENT_CARD_BASE;
    char header[24];
    snprintf(header, sizeof(header), "Card #%lu", (unsigned long)card_idx);

    popup_reset(app->popup);
    popup_set_header(app->popup, header, 64, 12, AlignCenter, AlignTop);
    popup_set_text(app->popup, "Trade not\nimplemented", 64, 32, AlignCenter, AlignTop);
    popup_set_timeout(app->popup, 1500);
    popup_enable_timeout(app->popup);
    view_dispatcher_switch_to_view(app->view_dispatcher, FlipClubViewPopup);
    return true;
}

void scene_collection_on_exit(void* context) {
    FlipClubApp* app = context;
    submenu_reset(app->submenu);
}
