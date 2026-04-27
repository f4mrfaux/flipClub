#pragma once

#include <stdint.h>
#include <stddef.h>
#include "../pet/pet_snapshot.h"

// Wire protocol for flipClub Sub-GHz battles.
// CC1101 max packet payload = 60 bytes. Frame overhead must stay tiny.

#define FCLB_MAGIC0 0xFC
#define FCLB_MAGIC1 0x1B

typedef enum {
    FclbOpHello   = 0x01,
    FclbOpReady   = 0x02,
    FclbOpMove    = 0x03,
    FclbOpResult  = 0x04,
    FclbOpBye     = 0x05,
} FclbOpcode;

// Frame envelope (8 bytes header + payload + 2 byte CRC = max 60).
// Payload max = 60 - 8 - 2 = 50 bytes. PetSnapshot (32) fits comfortably.
typedef struct {
    uint8_t  magic[2];     // FCLB_MAGIC0, FCLB_MAGIC1
    uint8_t  proto_ver;    // FLIPCLUB_PROTO_VER
    uint8_t  opcode;       // FclbOpcode
    uint8_t  seq;
    uint8_t  ack;
    uint16_t session_id;   // negotiated during NFC pairing
} __attribute__((packed)) FclbFrameHeader;

// Per-opcode payloads —————————————————————————

typedef struct {
    uint32_t nonce;             // for combined RNG seed
    uint8_t  snapshot_hash[4];  // first 4 bytes of FNV1a(snapshot) — sanity
} __attribute__((packed)) FclbHelloPayload;

typedef struct {
    PetSnapshot snapshot;       // 32 bytes
} __attribute__((packed)) FclbReadyPayload;

typedef struct {
    uint8_t round;              // 0..FLIPCLUB_ROUNDS-1
    uint8_t input_choice;       // BattleInput enum value
    uint8_t reserved[2];
} __attribute__((packed)) FclbMovePayload;

typedef struct {
    uint8_t round;
    int16_t hp_self_after;      // sender's HP, for cross-check
    int16_t hp_peer_after;      // sender's view of peer HP
    uint8_t fx_id;
} __attribute__((packed)) FclbResultPayload;

typedef struct {
    uint8_t reason;             // 0=normal, 1=mismatch, 2=timeout, 3=user_abort
} __attribute__((packed)) FclbByePayload;

#define FCLB_FRAME_MAX_BYTES 60
#define FCLB_PAYLOAD_MAX     (FCLB_FRAME_MAX_BYTES - sizeof(FclbFrameHeader) - 2)

_Static_assert(sizeof(FclbReadyPayload) <= FCLB_PAYLOAD_MAX, "Ready payload too big");

// CRC16/CCITT-FALSE over [header || payload].
uint16_t fclb_crc16(const uint8_t* data, size_t len);

// FNV1a 32-bit, used for snapshot hash + card collection bits.
uint32_t fclb_fnv1a(const uint8_t* data, size_t len);
