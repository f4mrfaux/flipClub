#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "proto.h"

// Thin wrapper around subghz_tx_rx_worker that handles framing.
// Single active link at a time per app.

typedef struct LinkSubghz LinkSubghz;

typedef void (*LinkRxCallback)(const FclbFrameHeader* hdr, const uint8_t* payload, size_t payload_len, void* ctx);

LinkSubghz* link_subghz_alloc(void);
void        link_subghz_free(LinkSubghz* link);

// Start TX/RX on the agreed frequency (must be region-allowed).
// Returns false if frequency disallowed by furi_hal_region.
bool link_subghz_start(LinkSubghz* link, uint32_t frequency_hz, uint16_t session_id);
void link_subghz_stop(LinkSubghz* link);

// Register RX callback (called from worker thread; keep work small or post a
// custom event back to the GUI thread).
void link_subghz_set_rx_callback(LinkSubghz* link, LinkRxCallback cb, void* ctx);

// Send a single frame. Builds header, computes CRC, writes through worker.
// Returns true on enqueue success.
bool link_subghz_send(
    LinkSubghz* link,
    FclbOpcode  opcode,
    uint8_t     seq,
    uint8_t     ack,
    const void* payload,
    size_t      payload_len);
