#include "proto.h"

// CRC-16/CCITT-FALSE: poly=0x1021, init=0xFFFF, no reflection, no final XOR.
uint16_t fclb_crc16(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFF;
    for(size_t i = 0; i < len; i++) {
        crc ^= ((uint16_t)data[i]) << 8;
        for(int b = 0; b < 8; b++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

// FNV-1a 32-bit: init=0x811C9DC5, mul=0x01000193, XOR-then-multiply per byte.
uint32_t fclb_fnv1a(const uint8_t* data, size_t len) {
    uint32_t h = 0x811C9DC5u;
    for(size_t i = 0; i < len; i++) {
        h ^= data[i];
        h *= 0x01000193u;
    }
    return h;
}
