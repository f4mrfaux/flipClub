#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "pet_snapshot.h"

#define FLIPCLUB_ROUNDS 4

typedef enum {
    BattleInputAttack = 0,    // mash A
    BattleInputDodge  = 1,    // hold left
    BattleInputTaunt  = 2,    // hold right
    BattleInputNone   = 3,    // missed window
} BattleInput;

typedef struct {
    int16_t hp_a_after;       // HP of side A after this round
    int16_t hp_b_after;       // HP of side B after this round
    int16_t damage_to_a;      // signed damage applied this round
    int16_t damage_to_b;
    uint8_t fx_id;            // animation hint: 0=clash, 1=dodge, 2=crit, 3=miss
    bool    is_decider;       // true on round 4
} BattleRound;

typedef struct {
    BattleRound rounds[FLIPCLUB_ROUNDS];
    int16_t     final_hp_a;
    int16_t     final_hp_b;
    bool        a_wins;       // outcome
    bool        draw;          // both KO'd same round (rare)
} BattleResult;

// Pure function: deterministic resolution.
// Same (a, b, seed, inputs_a, inputs_b) -> same BattleResult, every time.
// Inputs arrays must be FLIPCLUB_ROUNDS long.
void battle_engine_resolve(
    const PetSnapshot* a,
    const PetSnapshot* b,
    uint32_t           combined_seed,
    const BattleInput  inputs_a[FLIPCLUB_ROUNDS],
    const BattleInput  inputs_b[FLIPCLUB_ROUNDS],
    BattleResult*      out);

// Combine both sides' nonces into the shared seed (XOR — symmetric).
uint32_t battle_engine_combine_seed(uint32_t nonce_a, uint32_t nonce_b);

// Derive base attack/defense values from a snapshot. Exposed for unit tests.
uint16_t battle_engine_attack(const PetSnapshot* p);
uint16_t battle_engine_defense(const PetSnapshot* p);
