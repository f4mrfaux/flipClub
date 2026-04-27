#pragma once

#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/scene_manager.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <gui/modules/popup.h>
#include <gui/modules/variable_item_list.h>
#include <notification/notification.h>

#include "pet/pet_save.h"
#include "pet/pet_snapshot.h"
#include "pet/battle_engine.h"
#include "net/proto.h"
#include "net/link_subghz.h"
#include "net/pairing.h"

// One ID per registered View. Multiple scenes can route to the same shared
// module (Submenu/Widget) by re-skinning it on enter and switching here.
typedef enum {
    FlipClubViewMainMenu,   // Submenu — also used by class_picker, collection
    FlipClubViewTrade,      // Widget — also used by pair_nfc
    FlipClubViewPopup,      // Popup
    FlipClubViewPetCard,    // Custom view
    FlipClubViewBattle,     // Custom view
} FlipClubView;

typedef enum {
    FlipClubSceneMainMenu,
    FlipClubScenePetCard,
    FlipClubScenePairNfc,
    FlipClubSceneBattle,
    FlipClubSceneTrade,
    FlipClubSceneCollection,
    FlipClubSceneClassPicker,
    FlipClubSceneCount,
} FlipClubSceneId;

typedef enum {
    FlipClubCustomEventBack = 0x100,
    FlipClubCustomEventPaired,
    FlipClubCustomEventPairError,
    FlipClubCustomEventLinkRx,
    FlipClubCustomEventBattleDone,
    FlipClubCustomEventTradeDone,
    FlipClubCustomEventClassPicked,
} FlipClubCustomEvent;

typedef struct {
    Gui*               gui;
    ViewDispatcher*    view_dispatcher;
    SceneManager*      scene_manager;
    NotificationApp*   notifications;

    Submenu*           submenu;
    Widget*            widget;
    Popup*             popup;
    VariableItemList*  var_list;

    // Custom views (allocated lazily by their owning scenes).
    View*              pet_card_view;
    View*              battle_view;

    FlipClubSave       save;
    PetSnapshot        local_snapshot;
    PetSnapshot        peer_snapshot;
    PairResult         pair_result;
    BattleResult       last_battle;

    Pairing*           pairing;
    LinkSubghz*        link;
} FlipClubApp;

extern void (*const flipclub_scene_on_enter_handlers[])(void*);
extern bool (*const flipclub_scene_on_event_handlers[])(void*, SceneManagerEvent);
extern void (*const flipclub_scene_on_exit_handlers[])(void*);
extern const SceneManagerHandlers flipclub_scene_handlers;
