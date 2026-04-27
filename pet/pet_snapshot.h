#pragma once

#include <stdint.h>
#include <stdbool.h>

#define FLIPCLUB_NAME_LEN 8
#define FLIPCLUB_PROTO_VER 1

typedef enum {
    PetClassGeneralist = 0,
    PetClassSniffer = 1,
    PetClassTagger = 2,
    PetClassPayload = 3,
    PetClassMAX,
} PetClass;

typedef enum {
    PetMoodHappy = 0,
    PetMoodOk = 1,
    PetMoodAngry = 2,
} PetMood;

// 32-byte fixed snapshot — fits a single Sub-GHz packet payload.
// Sent over the wire AND used as the in-memory battle representation.
typedef struct {
    char     name[FLIPCLUB_NAME_LEN]; // null-terminated, opponent display
    uint32_t xp;                      // dolphin icounter
    uint16_t hp_max;                  // 100 + xp/20, capped to uint16
    uint16_t wins;
    uint16_t losses;
    uint8_t  level;                   // dolphin level
    uint8_t  mood;                    // PetMood
    uint8_t  pet_class;               // PetClass
    uint8_t  reserved[11];            // pad to 32 bytes
} __attribute__((packed)) PetSnapshot;

_Static_assert(sizeof(PetSnapshot) == 32, "PetSnapshot must be exactly 32 bytes");

// Forward decl — defined in pet_save.h
typedef struct FlipClubSave FlipClubSave;

// Build a snapshot from the live dolphin record + our save file.
// Returns true on success, false if dolphin record unavailable.
bool pet_snapshot_build(PetSnapshot* out, const FlipClubSave* save);

// Map dolphin butthurt (0-14) to PetMood band.
PetMood pet_mood_from_butthurt(uint32_t butthurt);
