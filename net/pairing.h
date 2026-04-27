#pragma once

#include <stdint.h>
#include <stdbool.h>

// NFC handshake: exchange a session ID + agreed Sub-GHz frequency between two
// nearby Flippers. One acts as "host" (NFC listener / tag emulator), the other
// as "joiner" (NFC poller / reader). The host picks the params; joiner reads.

#define FLIPCLUB_PAIR_FREQ_POOL_SIZE 6

typedef struct {
    uint16_t session_id;
    uint32_t frequency_hz;
} PairResult;

typedef enum {
    PairRoleHost   = 0,  // emulate NFC tag with our params
    PairRoleJoiner = 1,  // poll for the other Flipper's tag
} PairRole;

typedef struct Pairing Pairing;

typedef void (*PairCompleteCallback)(const PairResult* result, void* ctx);
typedef void (*PairErrorCallback)(const char* msg, void* ctx);

Pairing* pairing_alloc(void);
void     pairing_free(Pairing* p);

// Begin the handshake. Calls back exactly once (complete OR error) then stops.
// Returns false if the role can't start (e.g., NFC unavailable).
bool pairing_start(
    Pairing*             p,
    PairRole             role,
    PairCompleteCallback on_complete,
    PairErrorCallback    on_error,
    void*                ctx);

void pairing_stop(Pairing* p);

// Pick a region-allowed frequency from the pool. Used by the host role.
uint32_t pairing_pick_frequency(void);

// Generate a random 16-bit session ID (non-zero).
uint16_t pairing_make_session_id(void);
