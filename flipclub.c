#include "flipclub.h"

#include <furi.h>
#include <gui/view.h>

#define TAG "flipclub"

// Forward decls for scene handlers (defined in scenes/*.c).
void scene_main_menu_on_enter(void* context);
bool scene_main_menu_on_event(void* context, SceneManagerEvent event);
void scene_main_menu_on_exit(void* context);

void scene_pet_card_on_enter(void* context);
bool scene_pet_card_on_event(void* context, SceneManagerEvent event);
void scene_pet_card_on_exit(void* context);

void scene_pair_nfc_on_enter(void* context);
bool scene_pair_nfc_on_event(void* context, SceneManagerEvent event);
void scene_pair_nfc_on_exit(void* context);

void scene_battle_on_enter(void* context);
bool scene_battle_on_event(void* context, SceneManagerEvent event);
void scene_battle_on_exit(void* context);

void scene_trade_on_enter(void* context);
bool scene_trade_on_event(void* context, SceneManagerEvent event);
void scene_trade_on_exit(void* context);

void scene_collection_on_enter(void* context);
bool scene_collection_on_event(void* context, SceneManagerEvent event);
void scene_collection_on_exit(void* context);

void scene_class_picker_on_enter(void* context);
bool scene_class_picker_on_event(void* context, SceneManagerEvent event);
void scene_class_picker_on_exit(void* context);

// Scene-handler tables — order MUST match FlipClubSceneId in flipclub.h.
void (*const flipclub_scene_on_enter_handlers[])(void*) = {
    scene_main_menu_on_enter,
    scene_pet_card_on_enter,
    scene_pair_nfc_on_enter,
    scene_battle_on_enter,
    scene_trade_on_enter,
    scene_collection_on_enter,
    scene_class_picker_on_enter,
};

bool (*const flipclub_scene_on_event_handlers[])(void*, SceneManagerEvent) = {
    scene_main_menu_on_event,
    scene_pet_card_on_event,
    scene_pair_nfc_on_event,
    scene_battle_on_event,
    scene_trade_on_event,
    scene_collection_on_event,
    scene_class_picker_on_event,
};

void (*const flipclub_scene_on_exit_handlers[])(void*) = {
    scene_main_menu_on_exit,
    scene_pet_card_on_exit,
    scene_pair_nfc_on_exit,
    scene_battle_on_exit,
    scene_trade_on_exit,
    scene_collection_on_exit,
    scene_class_picker_on_exit,
};

const SceneManagerHandlers flipclub_scene_handlers = {
    .on_enter_handlers = flipclub_scene_on_enter_handlers,
    .on_event_handlers = flipclub_scene_on_event_handlers,
    .on_exit_handlers  = flipclub_scene_on_exit_handlers,
    .scene_num         = FlipClubSceneCount,
};

// Bridge ViewDispatcher -> SceneManager.
static bool flipclub_back_event_callback(void* context) {
    FlipClubApp* app = context;
    return scene_manager_handle_back_event(app->scene_manager);
}

static bool flipclub_custom_event_callback(void* context, uint32_t event) {
    FlipClubApp* app = context;
    return scene_manager_handle_custom_event(app->scene_manager, event);
}

static FlipClubApp* flipclub_app_alloc(void) {
    FlipClubApp* app = malloc(sizeof(FlipClubApp));
    if(!app) furi_crash("flipclub: OOM on app alloc");
    memset(app, 0, sizeof(FlipClubApp));

    app->gui           = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);

    app->view_dispatcher = view_dispatcher_alloc();
    app->scene_manager   = scene_manager_alloc(&flipclub_scene_handlers, app);

    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, flipclub_back_event_callback);
    view_dispatcher_set_custom_event_callback(app->view_dispatcher, flipclub_custom_event_callback);

    // Shared GUI modules — registered once, re-skinned per scene.
    app->submenu  = submenu_alloc();
    app->widget   = widget_alloc();
    app->popup    = popup_alloc();
    app->var_list = variable_item_list_alloc();

    // One View per shared module — the same Submenu/Widget can't be registered
    // under two IDs. Scenes that share a module reconfigure it on enter and
    // switch to the canonical ID.
    view_dispatcher_add_view(app->view_dispatcher, FlipClubViewMainMenu, submenu_get_view(app->submenu));
    view_dispatcher_add_view(app->view_dispatcher, FlipClubViewTrade,    widget_get_view(app->widget));
    view_dispatcher_add_view(app->view_dispatcher, FlipClubViewPopup,    popup_get_view(app->popup));

    // Custom views — owning scenes wire their draw/input callbacks on enter.
    app->pet_card_view = view_alloc();
    app->battle_view   = view_alloc();
    view_set_context(app->pet_card_view, app);
    view_set_context(app->battle_view, app);
    view_dispatcher_add_view(app->view_dispatcher, FlipClubViewPetCard, app->pet_card_view);
    view_dispatcher_add_view(app->view_dispatcher, FlipClubViewBattle,  app->battle_view);

    app->pairing = pairing_alloc();
    app->link    = link_subghz_alloc();

    pet_save_load(&app->save);

    return app;
}

static void flipclub_app_free(FlipClubApp* app) {
    pet_save_store(&app->save);

    link_subghz_free(app->link);
    pairing_free(app->pairing);

    view_dispatcher_remove_view(app->view_dispatcher, FlipClubViewMainMenu);
    view_dispatcher_remove_view(app->view_dispatcher, FlipClubViewTrade);
    view_dispatcher_remove_view(app->view_dispatcher, FlipClubViewPopup);
    view_dispatcher_remove_view(app->view_dispatcher, FlipClubViewPetCard);
    view_dispatcher_remove_view(app->view_dispatcher, FlipClubViewBattle);

    view_free(app->pet_card_view);
    view_free(app->battle_view);

    submenu_free(app->submenu);
    widget_free(app->widget);
    popup_free(app->popup);
    variable_item_list_free(app->var_list);

    scene_manager_free(app->scene_manager);
    view_dispatcher_free(app->view_dispatcher);

    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);

    free(app);
}

int32_t flipclub_app(void* p) {
    UNUSED(p);
    FlipClubApp* app = flipclub_app_alloc();

    FlipClubSceneId first =
        pet_save_class_chosen(&app->save) ? FlipClubSceneMainMenu : FlipClubSceneClassPicker;
    scene_manager_next_scene(app->scene_manager, first);

    FURI_LOG_I(TAG, "flipclub starting at scene %u", (unsigned)first);
    view_dispatcher_run(app->view_dispatcher);

    flipclub_app_free(app);
    return 0;
}
