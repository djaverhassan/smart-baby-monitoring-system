#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { RW_HEADER = 16, RW_MAX = 1528, RW_JOIN_SIZE = 92 };
enum { RW_ETH = 1, RW_COMMAND = 4, RW_REPLY = 5, RW_EVENT = 6 };
enum { RW_INIT = 0, RW_MODE = 1, RW_MAC = 2, RW_VERSION = 5, RW_JOIN = 7 };

typedef struct {
    uint32_t type, command;
    int32_t result;
    const uint8_t *data;
    uint16_t length;
} Packet;

void rw_header(uint8_t *dst, unsigned phase, uint16_t seq, uint16_t length);
bool rw_response(const uint8_t *header, unsigned phase, uint16_t seq,
                 uint16_t *length, bool *ready);
uint16_t rw_encode(uint8_t *dst, unsigned id, const uint8_t *data, uint16_t bytes);
bool rw_decode(Packet *packet, const uint8_t *frame, uint16_t bytes);
bool rw_join_data(uint8_t *dst, const char *ssid, const char *pass);
bool radio_boot(void);
bool radio_exchange(uint8_t *tx, uint16_t *pending, Packet *received);
bool radio_pending(void);
