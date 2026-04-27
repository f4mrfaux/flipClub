#include "../flipclub.h"

#include <furi.h>

#define TAG "flipclub"

static void class_item_cb(void* context, uint32_t index) {
    FlipClubApp* app = context;
    if(index < PetClassMAX) {
        app->save.pet_class = (uint8_t)index;
        pet_save_store(&app->save);
        FURI_LOG_I(TAG, "class set to %lu", (unsigned long)index);
        view_dispatcher_send_custom_event(
            app->view_dispatcher, FlipClubCustomEventClassPicked);
    }
}

void scene_class_picker_on_enter(void* context) {
    FlipClubApp* app = context;
    Submenu* m = app->submenu;
    submenu_reset(m);
    submenu_set_header(m, "Pick your class");
    submenu_add_item(m, "Generalist", PetClassGeneralist, class_item_cb, app);
    submenu_add_item(m, "Sniffer",    PetClassSniffer,    class_item_cb, app);
    submenu_add_item(m, "Tagger",     PetClassTagger,     class_item_cb, app);
    submenu_add_item(m, "Payload",    PetClassPayload,    class_item_cb, app);

    // Submenu module is shared; switch to the canonical submenu view ID.
    view_dispatcher_switch_to_view(app->view_dispatcher, FlipClubViewMainMenu);
}

bool scene_class_picker_on_event(void* context, SceneManagerEvent event) {
    FlipClubApp* app = context;
    if(event.type != SceneManagerEventTypeCustom) return false;
    if(event.event == FlipClubCustomEventClassPicked) {
        // First-run flow: replace this scene with the main menu so back-button
        // doesn't return to the picker.
        scene_manager_next_scene(app->scene_manager, FlipClubSceneMainMenu);
        return true;
    }
    return false;
}

void scene_class_picker_on_exit(void* context) {
    FlipClubApp* app = context;
    submenu_reset(app->submenu);
}
