#include "../flipclub.h"

#include <furi.h>

#define TAG "flipclub"

typedef enum {
    MainMenuItemBattle = 0,
    MainMenuItemTrade,
    MainMenuItemPetCard,
    MainMenuItemCollection,
} MainMenuItem;

static void main_menu_item_cb(void* context, uint32_t index) {
    FlipClubApp* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, index);
}

void scene_main_menu_on_enter(void* context) {
    FlipClubApp* app = context;
    Submenu* m = app->submenu;

    submenu_reset(m);
    submenu_set_header(m, "flipClub");
    submenu_add_item(m, "Battle",      MainMenuItemBattle,     main_menu_item_cb, app);
    submenu_add_item(m, "Trade Card",  MainMenuItemTrade,      main_menu_item_cb, app);
    submenu_add_item(m, "My Pet",      MainMenuItemPetCard,    main_menu_item_cb, app);
    submenu_add_item(m, "Collection",  MainMenuItemCollection, main_menu_item_cb, app);

    submenu_set_selected_item(
        m, scene_manager_get_scene_state(app->scene_manager, FlipClubSceneMainMenu));

    view_dispatcher_switch_to_view(app->view_dispatcher, FlipClubViewMainMenu);
}

bool scene_main_menu_on_event(void* context, SceneManagerEvent event) {
    FlipClubApp* app = context;
    if(event.type != SceneManagerEventTypeCustom) return false;

    scene_manager_set_scene_state(app->scene_manager, FlipClubSceneMainMenu, event.event);

    switch(event.event) {
    case MainMenuItemBattle:
        scene_manager_next_scene(app->scene_manager, FlipClubScenePairNfc);
        return true;
    case MainMenuItemTrade:
        scene_manager_next_scene(app->scene_manager, FlipClubSceneTrade);
        return true;
    case MainMenuItemPetCard:
        scene_manager_next_scene(app->scene_manager, FlipClubScenePetCard);
        return true;
    case MainMenuItemCollection:
        scene_manager_next_scene(app->scene_manager, FlipClubSceneCollection);
        return true;
    default:
        return false;
    }
}

void scene_main_menu_on_exit(void* context) {
    FlipClubApp* app = context;
    submenu_reset(app->submenu);
}
