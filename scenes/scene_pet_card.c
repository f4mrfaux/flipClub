#include "../flipclub.h"

#include <furi.h>
#include <gui/view.h>
#include <gui/elements.h>
#include <input/input.h>

#define TAG "flipclub"

static const char* class_label(uint8_t pet_class) {
    switch(pet_class) {
    case PetClassGeneralist: return "Generalist";
    case PetClassSniffer:    return "Sniffer";
    case PetClassTagger:     return "Tagger";
    case PetClassPayload:    return "Payload";
    default:                 return "?";
    }
}

static const char* mood_face(uint8_t mood) {
    switch(mood) {
    case PetMoodHappy: return "[:)]";
    case PetMoodOk:    return "[:|]";
    case PetMoodAngry: return "[>:(]";
    default:           return "[??]";
    }
}

static void pet_card_draw(Canvas* canvas, void* model) {
    UNUSED(model);
    // The View's context is the FlipClubApp* (set by the entry point). We
    // read the live snapshot directly off it — only this one scene draws to
    // pet_card_view, so no aliasing risk.
    extern FlipClubApp* scene_pet_card_app(void); // defined below
    FlipClubApp* app = scene_pet_card_app();
    if(!app) return;
    PetSnapshot* snap = &app->local_snapshot;

    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);

    char line[32];
    if(snap->name[0]) {
        snprintf(line, sizeof(line), "%s Lv%u", snap->name, (unsigned)snap->level);
    } else {
        snprintf(line, sizeof(line), "Dolphin Lv%u", (unsigned)snap->level);
    }
    canvas_draw_str(canvas, 2, 10, line);

    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 2, 22, mood_face(snap->mood));
    canvas_draw_str(canvas, 40, 22, class_label(snap->pet_class));

    char stat[32];
    snprintf(stat, sizeof(stat), "HP %u  XP %lu",
             (unsigned)snap->hp_max, (unsigned long)snap->xp);
    canvas_draw_str(canvas, 2, 36, stat);

    snprintf(stat, sizeof(stat), "ATK %u  DEF %u",
             (unsigned)battle_engine_attack(snap),
             (unsigned)battle_engine_defense(snap));
    canvas_draw_str(canvas, 2, 48, stat);

    snprintf(stat, sizeof(stat), "W %u  L %u",
             (unsigned)snap->wins, (unsigned)snap->losses);
    canvas_draw_str(canvas, 2, 60, stat);

    elements_button_left(canvas, "Back");
}

// File-scope app pointer, populated on enter / cleared on exit.
// Same pattern as scene_battle's g_scene — needed because the View draw
// callback only has the model pointer, and we don't want to allocate one.
static FlipClubApp* g_app = NULL;
FlipClubApp* scene_pet_card_app(void) { return g_app; }

static bool pet_card_input(InputEvent* event, void* context) {
    FlipClubApp* app = context;
    if(event->type == InputTypeShort && event->key == InputKeyBack) {
        view_dispatcher_send_custom_event(app->view_dispatcher, FlipClubCustomEventBack);
        return true;
    }
    return false;
}

void scene_pet_card_on_enter(void* context) {
    FlipClubApp* app = context;
    pet_snapshot_build(&app->local_snapshot, &app->save);
    g_app = app;

    view_set_draw_callback(app->pet_card_view, pet_card_draw);
    view_set_input_callback(app->pet_card_view, pet_card_input);
    view_set_context(app->pet_card_view, app);
    view_dispatcher_switch_to_view(app->view_dispatcher, FlipClubViewPetCard);
}

bool scene_pet_card_on_event(void* context, SceneManagerEvent event) {
    FlipClubApp* app = context;
    if(event.type == SceneManagerEventTypeCustom && event.event == FlipClubCustomEventBack) {
        scene_manager_previous_scene(app->scene_manager);
        return true;
    }
    return false;
}

void scene_pet_card_on_exit(void* context) {
    FlipClubApp* app = context;
    view_set_draw_callback(app->pet_card_view, NULL);
    view_set_input_callback(app->pet_card_view, NULL);
    g_app = NULL;
}
