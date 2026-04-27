#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "pet_snapshot.h"

#define FLIPCLUB_SAVE_MAGIC {'F','C','L','B'}
#define FLIPCLUB_SAVE_SCHEMA_VER 1
#define FLIPCLUB_SAVE_PATH "/ext/apps_data/flipclub/stats.bin"
#define FLIPCLUB_SAVE_DIR  "/ext/apps_data/flipclub"

typedef struct FlipClubSave {
    uint8_t  magic[4];                  // "FCLB"
    uint8_t  schema_ver;                // FLIPCLUB_SAVE_SCHEMA_VER
    uint8_t  pet_class;                 // PetClass; 0xFF means unset (first run)
    uint16_t wins;
    uint16_t losses;
    uint32_t total_battles;
    uint32_t cards_owned_bitmap_lo;     // collected opponent snapshots (hashed -> bit)
    uint32_t cards_owned_bitmap_hi;
    uint32_t reserved[4];
    uint32_t crc32;                     // crc over all preceding bytes
} __attribute__((packed)) FlipClubSave;

// Initialize defaults (class unset, zero record).
void pet_save_default(FlipClubSave* save);

// Load from disk. Returns true if a valid save existed; false if missing/corrupt
// (in which case `out` is filled with defaults).
bool pet_save_load(FlipClubSave* out);

// Persist to disk. Recomputes CRC. Returns true on success.
bool pet_save_store(FlipClubSave* save);

// Add an outcome to the running record.
void pet_save_record_battle(FlipClubSave* save, bool won);

// Mark a traded opponent as "collected" by hashing their snapshot.
void pet_save_add_card(FlipClubSave* save, const PetSnapshot* opp);

// Has the user picked a class yet?
bool pet_save_class_chosen(const FlipClubSave* save);
