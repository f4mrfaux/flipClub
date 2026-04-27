// Pragmatic v1: emulate a bare ISO14443-3A tag with a 7-byte UID carrying
// {magic=0xFC, session_id[2] LE, frequency_hz[4] LE}. ATQA=0x0044, SAK=0x00.
//
// Host (listener) completion signal: first ReceivedStandardFrame from a poller
// — by then the reader has already done collision resolution and read our UID,
// which is exactly the payload we want delivered. Joiner (poller) completion:
// Iso14443_3aPollerEventTypeReady, then read UID via nfc_poller_get_data().

#include "pairing.h"

#include <stdlib.h>
#include <string.h>

#include <furi.h>
#include <furi_hal_random.h>
#include <furi_hal_region.h>

#include <lib/nfc/nfc.h>
#include <lib/nfc/nfc_listener.h>
#include <lib/nfc/nfc_poller.h>
#include <lib/nfc/protocols/nfc_generic_event.h>
#include <lib/nfc/protocols/nfc_protocol.h>
#include <lib/nfc/protocols/iso14443_3a/iso14443_3a.h>
#include <lib/nfc/protocols/iso14443_3a/iso14443_3a_listener.h>
#include <lib/nfc/protocols/iso14443_3a/iso14443_3a_poller.h>

#define TAG "flipclub"

#define PAIR_MAGIC          0xFC
#define PAIR_UID_LEN        ISO14443_3A_UID_7_BYTES
#define PAIR_ATQA_LO        0x44 // 7-byte UID indicator (low byte first per SDK convention)
#define PAIR_ATQA_HI        0x00
#define PAIR_SAK            0x00

struct Pairing {
    Nfc*                 nfc;
    NfcListener*         listener;     // when role == host
    NfcPoller*           poller;       // when role == joiner
    PairRole             role;
    PairResult           result;       // populated on success (host: from picked params; joiner: from UID)
    PairCompleteCallback on_complete;
    PairErrorCallback    on_error;
    void*                cb_ctx;
    bool                 active;
    bool                 fired;        // ensures exactly-once callback dispatch
};

// Frequency pool — region-allowed subset is selected at runtime.
static const uint32_t FREQ_POOL[FLIPCLUB_PAIR_FREQ_POOL_SIZE] = {
    433920000, 433420000, 434420000,   // EU/US 433 ISM
    868350000, 915000000, 916000000,   // EU 868, US 915
};

// ---------------------------------------------------------------------------
// Public utility helpers
// ---------------------------------------------------------------------------

uint32_t pairing_pick_frequency(void) {
    uint32_t start = furi_hal_random_get() % FLIPCLUB_PAIR_FREQ_POOL_SIZE;
    for(uint32_t i = 0; i < FLIPCLUB_PAIR_FREQ_POOL_SIZE; i++) {
        uint32_t idx = (start + i) % FLIPCLUB_PAIR_FREQ_POOL_SIZE;
        uint32_t hz  = FREQ_POOL[idx];
        if(furi_hal_region_is_frequency_allowed(hz)) {
            return hz;
        }
    }
    FURI_LOG_W(TAG, "no region-allowed freq in pool; defaulting to %lu", (unsigned long)FREQ_POOL[0]);
    return FREQ_POOL[0];
}

uint16_t pairing_make_session_id(void) {
    // Force-set low bit to guarantee non-zero. Any value other than 0 is fine —
    // the receiver only filters frames by exact-match session_id, so 0x0001 is
    // valid. Don't reject it (the prior reject + fixed fallback enabled cross-
    // session injection if hardware RNG was stuck).
    return (uint16_t)(furi_hal_random_get() & 0xFFFFu) | 0x0001u;
}

// ---------------------------------------------------------------------------
// UID encoding / decoding
// ---------------------------------------------------------------------------

static void pair_encode_uid(uint8_t uid[PAIR_UID_LEN], uint16_t session_id, uint32_t freq_hz) {
    uid[0] = PAIR_MAGIC;
    uid[1] = (uint8_t)(session_id & 0xFF);
    uid[2] = (uint8_t)((session_id >> 8) & 0xFF);
    uid[3] = (uint8_t)(freq_hz & 0xFF);
    uid[4] = (uint8_t)((freq_hz >> 8) & 0xFF);
    uid[5] = (uint8_t)((freq_hz >> 16) & 0xFF);
    uid[6] = (uint8_t)((freq_hz >> 24) & 0xFF);
}

static bool pair_decode_uid(const uint8_t* uid, size_t uid_len, PairResult* out) {
    if(!uid || uid_len < PAIR_UID_LEN) return false;
    if(uid[0] != PAIR_MAGIC) return false;
    out->session_id   = (uint16_t)uid[1] | ((uint16_t)uid[2] << 8);
    out->frequency_hz = (uint32_t)uid[3] | ((uint32_t)uid[4] << 8) |
                        ((uint32_t)uid[5] << 16) | ((uint32_t)uid[6] << 24);
    return true;
}

// ---------------------------------------------------------------------------
// One-shot callback dispatch (idempotent guard)
// ---------------------------------------------------------------------------

static void pair_fire_complete(Pairing* p) {
    if(p->fired) return;
    p->fired = true;
    if(p->on_complete) p->on_complete(&p->result, p->cb_ctx);
}

__attribute__((unused))
static void pair_fire_error(Pairing* p, const char* msg) {
    if(p->fired) return;
    p->fired = true;
    if(p->on_error) p->on_error(msg, p->cb_ctx);
}

// ---------------------------------------------------------------------------
// NFC event callbacks
// ---------------------------------------------------------------------------

// Host: emulating a tag. We complete the moment a reader completes activation
// and starts sending standard frames — at that point our UID has been read.
static NfcCommand pair_listener_cb(NfcGenericEvent event, void* context) {
    Pairing* p = context;
    if(event.protocol != NfcProtocolIso14443_3a) return NfcCommandContinue;

    const Iso14443_3aListenerEvent* ev = event.event_data;
    if(!ev) return NfcCommandContinue;

    // ReceivedStandardFrame == reader finished anti-collision + SELECT and is
    // now talking to us in protocol mode → it definitely has our UID.
    if(ev->type == Iso14443_3aListenerEventTypeReceivedStandardFrame) {
        FURI_LOG_I(TAG, "pairing: host saw poller read; sid=0x%04X freq=%lu",
                   p->result.session_id, (unsigned long)p->result.frequency_hz);
        pair_fire_complete(p);
        return NfcCommandStop;
    }

    return NfcCommandContinue;
}

// Joiner: poll for a flipClub tag. Validate magic; ignore stray tags.
static NfcCommand pair_poller_cb(NfcGenericEvent event, void* context) {
    Pairing* p = context;
    if(event.protocol != NfcProtocolIso14443_3a) return NfcCommandContinue;

    const Iso14443_3aPollerEvent* ev = event.event_data;
    if(!ev) return NfcCommandContinue;

    if(ev->type == Iso14443_3aPollerEventTypeReady) {
        // Cast required: nfc_poller_get_data returns const NfcDeviceData* (base
        // opaque type); the protocol-specific getter expects const Iso14443_3aData*.
        const Iso14443_3aData* data =
            (const Iso14443_3aData*)nfc_poller_get_data(p->poller);
        if(!data) return NfcCommandReset;

        size_t uid_len = 0;
        const uint8_t* uid = iso14443_3a_get_uid(data, &uid_len);

        PairResult res;
        if(pair_decode_uid(uid, uid_len, &res)) {
            p->result = res;
            FURI_LOG_I(TAG, "pairing: joiner got sid=0x%04X freq=%lu",
                       res.session_id, (unsigned long)res.frequency_hz);
            pair_fire_complete(p);
            return NfcCommandStop;
        }

        // Unrelated tag — keep polling. NfcCommandReset releases this card so
        // the poller can re-detect another one.
        FURI_LOG_D(TAG, "pairing: ignoring non-flipClub tag (uid_len=%u, magic=0x%02X)",
                   (unsigned)uid_len, uid_len ? uid[0] : 0);
        return NfcCommandReset;
    } else if(ev->type == Iso14443_3aPollerEventTypeError) {
        // Transient activation error — keep polling.
        return NfcCommandReset;
    }

    return NfcCommandContinue;
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

Pairing* pairing_alloc(void) {
    Pairing* p = malloc(sizeof(Pairing));
    if(!p) return NULL;
    memset(p, 0, sizeof(*p));
    p->nfc = nfc_alloc();
    if(!p->nfc) {
        free(p);
        return NULL;
    }
    return p;
}

void pairing_free(Pairing* p) {
    if(!p) return;
    pairing_stop(p);
    if(p->nfc) {
        nfc_free(p->nfc);
        p->nfc = NULL;
    }
    free(p);
}

bool pairing_start(
    Pairing*             p,
    PairRole             role,
    PairCompleteCallback on_complete,
    PairErrorCallback    on_error,
    void*                ctx) {

    if(!p || !p->nfc) return false;
    if(p->active) {
        FURI_LOG_W(TAG, "pairing_start called while already active");
        return false;
    }

    p->role        = role;
    p->on_complete = on_complete;
    p->on_error    = on_error;
    p->cb_ctx      = ctx;
    p->fired       = false;
    memset(&p->result, 0, sizeof(p->result));

    if(role == PairRoleHost) {
        // Pick params, build emulated tag data, start listener.
        p->result.session_id   = pairing_make_session_id();
        p->result.frequency_hz = pairing_pick_frequency();

        Iso14443_3aData* data = iso14443_3a_alloc();
        if(!data) {
            FURI_LOG_E(TAG, "pairing: iso14443_3a_alloc failed");
            return false;
        }

        uint8_t uid[PAIR_UID_LEN];
        pair_encode_uid(uid, p->result.session_id, p->result.frequency_hz);

        const uint8_t atqa[2] = {PAIR_ATQA_LO, PAIR_ATQA_HI};
        iso14443_3a_set_uid(data, uid, PAIR_UID_LEN);
        iso14443_3a_set_atqa(data, atqa);
        iso14443_3a_set_sak(data, PAIR_SAK);

        p->listener = nfc_listener_alloc(p->nfc, NfcProtocolIso14443_3a, data);
        // The listener copies the data internally; free our staging copy.
        iso14443_3a_free(data);

        if(!p->listener) {
            FURI_LOG_E(TAG, "pairing: nfc_listener_alloc failed");
            return false;
        }

        nfc_listener_start(p->listener, pair_listener_cb, p);
        p->active = true;
        FURI_LOG_I(TAG, "pairing: host listening; sid=0x%04X freq=%lu",
                   p->result.session_id, (unsigned long)p->result.frequency_hz);
        return true;

    } else { // PairRoleJoiner
        p->poller = nfc_poller_alloc(p->nfc, NfcProtocolIso14443_3a);
        if(!p->poller) {
            FURI_LOG_E(TAG, "pairing: nfc_poller_alloc failed");
            return false;
        }
        nfc_poller_start(p->poller, pair_poller_cb, p);
        p->active = true;
        FURI_LOG_I(TAG, "pairing: joiner polling for flipClub tag");
        return true;
    }
}

void pairing_stop(Pairing* p) {
    if(!p) return;
    if(!p->active) return;

    if(p->listener) {
        nfc_listener_stop(p->listener);
        nfc_listener_free(p->listener);
        p->listener = NULL;
    }
    if(p->poller) {
        nfc_poller_stop(p->poller);
        nfc_poller_free(p->poller);
        p->poller = NULL;
    }
    p->active = false;
    FURI_LOG_D(TAG, "pairing: stopped");
}
