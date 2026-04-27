#include "link_subghz.h"

#include <stdlib.h>
#include <string.h>

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_region.h>
#include <lib/subghz/subghz_tx_rx_worker.h>
#include <lib/subghz/devices/devices.h>
#include <lib/subghz/devices/cc1101_int/cc1101_int_interconnect.h>

#define TAG "flipclub"

struct LinkSubghz {
    SubGhzTxRxWorker* worker;
    const SubGhzDevice* device;
    uint16_t session_id;
    uint32_t frequency_hz;
    LinkRxCallback rx_cb;
    void* rx_ctx;
    bool started;
    FuriMutex* mutex; // protects rx_cb/rx_ctx swaps; on_have_read fires from worker thread
};

// Fires on the SubGhz worker thread. Consumer's callback runs here too —
// it MUST bounce to the GUI thread (e.g. view_dispatcher_send_custom_event).
static void link_subghz_on_have_read(void* ctx) {
    LinkSubghz* self = ctx;
    uint8_t buf[FCLB_FRAME_MAX_BYTES];
    while(subghz_tx_rx_worker_available(self->worker)) {
        size_t got = subghz_tx_rx_worker_read(self->worker, buf, sizeof(buf));
        if(got < sizeof(FclbFrameHeader) + 2) continue;

        FclbFrameHeader* hdr = (FclbFrameHeader*)buf;
        if(hdr->magic[0] != FCLB_MAGIC0 || hdr->magic[1] != FCLB_MAGIC1) continue;
        if(hdr->proto_ver != FLIPCLUB_PROTO_VER) continue;
        if(hdr->session_id != self->session_id) continue;

        size_t payload_len = got - sizeof(FclbFrameHeader) - 2;
        uint16_t got_crc = (uint16_t)(buf[got - 2] | ((uint16_t)buf[got - 1] << 8));
        uint16_t want_crc = fclb_crc16(buf, got - 2);
        if(got_crc != want_crc) {
            FURI_LOG_E(TAG, "crc mismatch");
            continue;
        }

        furi_mutex_acquire(self->mutex, FuriWaitForever);
        LinkRxCallback cb = self->rx_cb;
        void* cb_ctx = self->rx_ctx;
        furi_mutex_release(self->mutex);
        if(cb) cb(hdr, buf + sizeof(FclbFrameHeader), payload_len, cb_ctx);
    }
}

LinkSubghz* link_subghz_alloc(void) {
    LinkSubghz* self = malloc(sizeof(LinkSubghz));
    if(!self) return NULL;
    memset(self, 0, sizeof(*self));

    subghz_devices_init();
    self->device = subghz_devices_get_by_name(SUBGHZ_DEVICE_CC1101_INT_NAME);
    self->worker = subghz_tx_rx_worker_alloc();
    self->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    return self;
}

void link_subghz_free(LinkSubghz* self) {
    if(!self) return;
    link_subghz_stop(self);
    if(self->worker) subghz_tx_rx_worker_free(self->worker);
    if(self->mutex) furi_mutex_free(self->mutex);
    subghz_devices_deinit();
    free(self);
}

bool link_subghz_start(LinkSubghz* self, uint32_t frequency_hz, uint16_t session_id) {
    if(!self) return false;
    if(!furi_hal_region_is_frequency_allowed(frequency_hz)) {
        FURI_LOG_E(TAG, "freq %lu disallowed", (unsigned long)frequency_hz);
        return false;
    }

    self->session_id = session_id;
    self->frequency_hz = frequency_hz;

    if(!subghz_tx_rx_worker_start(self->worker, self->device, frequency_hz)) {
        FURI_LOG_E(TAG, "worker start failed");
        return false;
    }

    subghz_tx_rx_worker_set_callback_have_read(self->worker, link_subghz_on_have_read, self);
    self->started = true;
    return true;
}

void link_subghz_stop(LinkSubghz* self) {
    if(!self || !self->started) return;
    subghz_tx_rx_worker_stop(self->worker);
    self->started = false;
}

void link_subghz_set_rx_callback(LinkSubghz* self, LinkRxCallback cb, void* ctx) {
    if(!self) return;
    furi_mutex_acquire(self->mutex, FuriWaitForever);
    self->rx_cb = cb;
    self->rx_ctx = ctx;
    furi_mutex_release(self->mutex);
}

bool link_subghz_send(
    LinkSubghz* self,
    FclbOpcode opcode,
    uint8_t seq,
    uint8_t ack,
    const void* payload,
    size_t payload_len) {
    if(!self || !self->started) return false;
    if(payload_len > FCLB_PAYLOAD_MAX) {
        FURI_LOG_E(TAG, "oversize payload %u", (unsigned)payload_len);
        return false;
    }

    uint8_t buf[FCLB_FRAME_MAX_BYTES];
    FclbFrameHeader* hdr = (FclbFrameHeader*)buf;
    hdr->magic[0] = FCLB_MAGIC0;
    hdr->magic[1] = FCLB_MAGIC1;
    hdr->proto_ver = FLIPCLUB_PROTO_VER;
    hdr->opcode = (uint8_t)opcode;
    hdr->seq = seq;
    hdr->ack = ack;
    hdr->session_id = self->session_id; // STM32WB55 little-endian both sides

    if(payload_len && payload) {
        memcpy(buf + sizeof(FclbFrameHeader), payload, payload_len);
    }

    size_t crc_off = sizeof(FclbFrameHeader) + payload_len;
    uint16_t crc = fclb_crc16(buf, crc_off);
    buf[crc_off] = (uint8_t)(crc & 0xFF);
    buf[crc_off + 1] = (uint8_t)((crc >> 8) & 0xFF);

    return subghz_tx_rx_worker_write(self->worker, buf, crc_off + 2);
}
