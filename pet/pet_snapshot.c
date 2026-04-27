#include "pet_snapshot.h"
#include "pet_save.h"

#include <furi.h>
#include <dolphin/dolphin.h>
#include <string.h>

PetMood pet_mood_from_butthurt(uint32_t butthurt) {
    if(butthurt <= 4) return PetMoodHappy;
    if(butthurt <= 9) return PetMoodOk;
    return PetMoodAngry;
}

bool pet_snapshot_build(PetSnapshot* out, const FlipClubSave* save) {
    if(!out) {
        FURI_LOG_E("flipclub", "snapshot_build: null out");
        return false;
    }

    Dolphin* dolphin = furi_record_open(RECORD_DOLPHIN);
    if(!dolphin) {
        FURI_LOG_E("flipclub", "snapshot_build: dolphin record unavailable");
        return false;
    }
    DolphinStats stats = dolphin_stats(dolphin);
    furi_record_close(RECORD_DOLPHIN);

    memset(out, 0, sizeof(*out));

    // Default name; UI layer can override before TX if user sets one.
    const char* nm = "Flipper";
    strncpy(out->name, nm, FLIPCLUB_NAME_LEN - 1);
    out->name[FLIPCLUB_NAME_LEN - 1] = '\0';

    out->xp    = stats.icounter;
    out->level = stats.level;
    out->mood  = (uint8_t)pet_mood_from_butthurt(stats.butthurt);

    uint32_t hp = 100u + (stats.icounter / 20u);
    if(hp > 0xFFFFu) hp = 0xFFFFu;
    out->hp_max = (uint16_t)hp;

    if(save) {
        out->wins      = save->wins;
        out->losses    = save->losses;
        out->pet_class = (save->pet_class < (uint8_t)PetClassMAX) ? save->pet_class
                                                                  : (uint8_t)PetClassGeneralist;
    } else {
        out->wins      = 0;
        out->losses    = 0;
        out->pet_class = (uint8_t)PetClassGeneralist;
    }

    return true;
}
