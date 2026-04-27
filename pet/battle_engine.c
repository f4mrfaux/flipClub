#include "battle_engine.h"

#include <stdint.h>
#include <stdbool.h>
#include <string.h>

static inline int16_t i16_max(int16_t a, int16_t b) { return a > b ? a : b; }

static inline uint8_t log_floor_u32(uint32_t v) {
    if(v == 0) return 0;
    return (uint8_t)(31 - __builtin_clz(v));
}

static inline int8_t class_attack_bonus(uint8_t c) {
    switch(c) {
    case PetClassSniffer: return 3;
    case PetClassPayload: return 5;
    default:              return 0;
    }
}

static inline int8_t class_defense_bonus(uint8_t c) {
    switch(c) {
    case PetClassTagger:  return 3;
    case PetClassPayload: return -2;
    default:              return 0;
    }
}

uint16_t battle_engine_attack(const PetSnapshot* p) {
    uint32_t lg = log_floor_u32(p->xp + 1u);
    int32_t v = 10 + (int32_t)(lg * 6u) + (int32_t)p->level * 4 + class_attack_bonus(p->pet_class);
    if(v < 0) v = 0;
    return (uint16_t)v;
}

uint16_t battle_engine_defense(const PetSnapshot* p) {
    uint32_t lg = log_floor_u32(p->xp + 1u);
    int32_t v = 5 + (int32_t)(lg * 4u) + (int32_t)p->level * 3 + class_defense_bonus(p->pet_class);
    if(v < 0) v = 0;
    return (uint16_t)v;
}

static inline uint32_t apply_attack_mood(uint16_t base, uint8_t mood) {
    if(mood == PetMoodHappy) return ((uint32_t)base * 110u) / 100u;
    if(mood == PetMoodAngry) return ((uint32_t)base * 95u)  / 100u;
    return base;
}

static inline uint32_t apply_defense_mood(uint16_t base, uint8_t mood) {
    if(mood == PetMoodAngry) return ((uint32_t)base * 115u) / 100u;
    return base;
}

static inline uint8_t mood_crit_bonus(uint8_t mood) {
    return (mood == PetMoodAngry) ? 5u : 0u;
}

static inline uint32_t xorshift32(uint32_t* s) {
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    if(x == 0) x = 0xA5A5A5A5u; // xorshift cannot escape zero
    *s = x;
    return x;
}

uint32_t battle_engine_combine_seed(uint32_t nonce_a, uint32_t nonce_b) {
    // XOR with const so combine(0,0) != 0
    return nonce_a ^ nonce_b ^ 0xDEADBEEFu;
}

void battle_engine_resolve(
    const PetSnapshot* a,
    const PetSnapshot* b,
    uint32_t           combined_seed,
    const BattleInput  inputs_a[FLIPCLUB_ROUNDS],
    const BattleInput  inputs_b[FLIPCLUB_ROUNDS],
    BattleResult*      out) {

    memset(out, 0, sizeof(*out));

    uint16_t atk_a = (uint16_t)apply_attack_mood(battle_engine_attack(a), a->mood);
    uint16_t def_a = (uint16_t)apply_defense_mood(battle_engine_defense(a), a->mood);
    uint16_t atk_b = (uint16_t)apply_attack_mood(battle_engine_attack(b), b->mood);
    uint16_t def_b = (uint16_t)apply_defense_mood(battle_engine_defense(b), b->mood);

    int16_t hp_a = (int16_t)a->hp_max;
    int16_t hp_b = (int16_t)b->hp_max;

    // Carry-over taunt buff: opponent's NEXT round outgoing damage +20%.
    bool a_taunted_last = false;
    bool b_taunted_last = false;

    for(uint8_t r = 0; r < FLIPCLUB_ROUNDS; ++r) {
        BattleRound* br = &out->rounds[r];
        br->is_decider = (r == FLIPCLUB_ROUNDS - 1);

        // Mix the round index into the seed so each round draws fresh bits.
        uint32_t state = combined_seed ^ (0x9E3779B9u * (uint32_t)(r + 1));

        uint32_t roll_a = xorshift32(&state) % 100u;
        uint32_t roll_b = xorshift32(&state) % 100u;

        BattleInput in_a = inputs_a[r];
        BattleInput in_b = inputs_b[r];

        // Effective defenses (taunt-this-round drops own defense 10%)
        uint32_t eff_def_a = def_a;
        uint32_t eff_def_b = def_b;
        if(in_a == BattleInputTaunt) eff_def_a = (eff_def_a * 90u) / 100u;
        if(in_b == BattleInputTaunt) eff_def_b = (eff_def_b * 90u) / 100u;

        // Decider attack bonus: side with higher entering HP gets +1 to attack roll.
        uint32_t bonus_atk_a = 0, bonus_atk_b = 0;
        if(br->is_decider) {
            if(hp_a > hp_b) bonus_atk_a = 1;
            else if(hp_b > hp_a) bonus_atk_b = 1;
        }

        int32_t base_a_to_b = (int32_t)atk_a + (int32_t)bonus_atk_a
                              - (int32_t)(eff_def_b / 2u) + (int32_t)(roll_a % 11u) - 5;
        int32_t base_b_to_a = (int32_t)atk_b + (int32_t)bonus_atk_b
                              - (int32_t)(eff_def_a / 2u) + (int32_t)(roll_b % 11u) - 5;
        if(base_a_to_b < 1) base_a_to_b = 1;
        if(base_b_to_a < 1) base_b_to_a = 1;

        uint32_t out_a = (uint32_t)base_a_to_b;
        uint32_t out_b = (uint32_t)base_b_to_a;

        // Attack mash boosts outgoing
        if(in_a == BattleInputAttack) out_a = (out_a * 115u) / 100u;
        if(in_b == BattleInputAttack) out_b = (out_b * 115u) / 100u;

        // Carried taunt buff from previous round: opponent (taunter) takes more
        if(b_taunted_last) out_a = (out_a * 120u) / 100u;
        if(a_taunted_last) out_b = (out_b * 120u) / 100u;

        // Crit checks (per side)
        uint8_t fx = 0;
        uint32_t crit_a_roll = xorshift32(&state) % 100u;
        if(crit_a_roll < (5u + mood_crit_bonus(a->mood))) {
            out_a *= 2u;
            fx = 2;
        }
        uint32_t crit_b_roll = xorshift32(&state) % 100u;
        if(crit_b_roll < (5u + mood_crit_bonus(b->mood))) {
            out_b *= 2u;
            fx = 2;
        }

        // Decider 1.5x both sides
        if(br->is_decider) {
            out_a = (out_a * 150u) / 100u;
            out_b = (out_b * 150u) / 100u;
        }

        // Dodge halves incoming
        uint32_t inc_a = out_b;
        uint32_t inc_b = out_a;
        if(in_a == BattleInputDodge) { inc_a /= 2u; if(fx == 0) fx = 1; }
        if(in_b == BattleInputDodge) { inc_b /= 2u; if(fx == 0) fx = 1; }

        // Miss: both rolls below 10 — overrides clash but not crit/dodge
        if(roll_a < 10u && roll_b < 10u && fx == 0) fx = 3;

        // KO clamp: if a side already at 0 entering, no exchange happens this round
        if(hp_a <= 0) { inc_a = 0; inc_b = 0; }
        if(hp_b <= 0) { inc_a = 0; inc_b = 0; }

        if(inc_a > 32767u) inc_a = 32767u;
        if(inc_b > 32767u) inc_b = 32767u;

        hp_a -= (int16_t)inc_a;
        hp_b -= (int16_t)inc_b;
        if(hp_a < 0) hp_a = 0;
        if(hp_b < 0) hp_b = 0;

        br->damage_to_a = (int16_t)inc_a;
        br->damage_to_b = (int16_t)inc_b;
        br->hp_a_after  = hp_a;
        br->hp_b_after  = hp_b;
        br->fx_id       = fx;

        a_taunted_last = (in_a == BattleInputTaunt);
        b_taunted_last = (in_b == BattleInputTaunt);
    }

    out->final_hp_a = hp_a;
    out->final_hp_b = hp_b;
    out->draw       = (hp_a == hp_b);
    out->a_wins     = (hp_a > hp_b);
}
