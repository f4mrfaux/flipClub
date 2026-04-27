#include "pet_save.h"
#include "../net/proto.h"

#include <furi.h>
#include <storage/storage.h>
#include <string.h>

static uint32_t crc32_ieee(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for(size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for(int b = 0; b < 8; ++b) {
            uint32_t mask = -(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

static uint32_t save_compute_crc(const FlipClubSave* save) {
    return crc32_ieee((const uint8_t*)save, sizeof(FlipClubSave) - sizeof(uint32_t));
}

void pet_save_default(FlipClubSave* save) {
    if(!save) return;
    memset(save, 0, sizeof(*save));
    const uint8_t magic[4] = FLIPCLUB_SAVE_MAGIC;
    memcpy(save->magic, magic, 4);
    save->schema_ver = FLIPCLUB_SAVE_SCHEMA_VER;
    save->pet_class  = 0xFF; // unset → first-run class picker
    save->crc32      = save_compute_crc(save);
}

bool pet_save_class_chosen(const FlipClubSave* save) {
    return save && save->pet_class < (uint8_t)PetClassMAX;
}

bool pet_save_load(FlipClubSave* out) {
    if(!out) return false;
    pet_save_default(out);

    Storage* storage = furi_record_open(RECORD_STORAGE);
    File* f = storage_file_alloc(storage);
    bool ok = false;

    do {
        if(!storage_file_open(f, FLIPCLUB_SAVE_PATH, FSAM_READ, FSOM_OPEN_EXISTING)) {
            FURI_LOG_E("flipclub", "save_load: open failed");
            break;
        }
        FlipClubSave tmp;
        uint16_t got = storage_file_read(f, &tmp, sizeof(tmp));
        storage_file_close(f);
        if(got != sizeof(tmp)) {
            FURI_LOG_E("flipclub", "save_load: short read %u", got);
            break;
        }
        const uint8_t magic[4] = FLIPCLUB_SAVE_MAGIC;
        if(memcmp(tmp.magic, magic, 4) != 0) {
            FURI_LOG_E("flipclub", "save_load: bad magic");
            break;
        }
        if(tmp.schema_ver != FLIPCLUB_SAVE_SCHEMA_VER) {
            FURI_LOG_E("flipclub", "save_load: schema %u unsupported", tmp.schema_ver);
            break;
        }
        uint32_t want = tmp.crc32;
        tmp.crc32 = 0;
        uint32_t got_crc = save_compute_crc(&tmp);
        tmp.crc32 = want;
        if(got_crc != want) {
            FURI_LOG_E("flipclub", "save_load: crc mismatch");
            break;
        }
        memcpy(out, &tmp, sizeof(tmp));
        ok = true;
    } while(0);

    storage_file_free(f);
    furi_record_close(RECORD_STORAGE);
    return ok;
}

bool pet_save_store(FlipClubSave* save) {
    if(!save) return false;
    save->crc32 = 0;
    save->crc32 = save_compute_crc(save);

    Storage* storage = furi_record_open(RECORD_STORAGE);
    storage_simply_mkdir(storage, FLIPCLUB_SAVE_DIR);
    File* f = storage_file_alloc(storage);
    bool ok = false;

    if(storage_file_open(f, FLIPCLUB_SAVE_PATH, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
        uint16_t wrote = storage_file_write(f, save, sizeof(*save));
        ok = (wrote == sizeof(*save));
        if(!ok) FURI_LOG_E("flipclub", "save_store: short write %u", wrote);
        storage_file_close(f);
    } else {
        FURI_LOG_E("flipclub", "save_store: open failed");
    }

    storage_file_free(f);
    furi_record_close(RECORD_STORAGE);
    return ok;
}

void pet_save_record_battle(FlipClubSave* save, bool won) {
    if(!save) return;
    if(won) {
        if(save->wins < 0xFFFFu) save->wins++;
    } else {
        if(save->losses < 0xFFFFu) save->losses++;
    }
    save->total_battles++;
}

void pet_save_add_card(FlipClubSave* save, const PetSnapshot* opp) {
    if(!save || !opp) return;
    uint32_t h = fclb_fnv1a((const uint8_t*)opp, sizeof(PetSnapshot));
    uint8_t bit = (uint8_t)(h & 0x3Fu);
    if(bit < 32) {
        save->cards_owned_bitmap_lo |= (1u << bit);
    } else {
        save->cards_owned_bitmap_hi |= (1u << (bit - 32));
    }
}
