/* Independent little-endian framing for RW007 v2.x.
 * Protocol reference: RT-Thread-packages/rw007, spi_wifi_rw007.h and .c.
 * No RT-Thread structures, compiler bitfields or unaligned word accesses. */
#include "rw007.h"
#include <string.h>

static void put16(uint8_t *b, uint16_t v)
{
    b[0] = (uint8_t)v;
    b[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *b, uint32_t v)
{
    put16(b, v);
    put16(b + 2, v >> 16);
}

static uint16_t get16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static uint32_t get32(const uint8_t *p)
{
    return get16(p) | ((uint32_t)get16(p + 2) << 16);
}

void rw_header(uint8_t *dst, unsigned phase, uint16_t seq, uint16_t length)
{
    put32(dst, ((phase << 4) | 1U) << 8);
    put16(dst + 4, seq);
    put16(dst + 6, length);
    put32(dst + 8, 0x67452301);
    put32(dst + 12, 0xefcdab89);
}

bool rw_response(const uint8_t *h, unsigned phase, uint16_t seq,
                 uint16_t *length, bool *ready)
{
    if ((h[1] >> 4) != phase || get32(h+8) != 0x98badcfe ||
        get32(h+12) != 0x10325476 || (phase == 4 && get16(h+4) != seq)) return false;
    *length = get16(h+6);
    *ready = (h[1] & 1) != 0;
    return *length <= RW_MAX;
}

uint16_t rw_encode(uint8_t *dst, unsigned id, const uint8_t *data, uint16_t bytes)
{
    if (bytes > RW_MAX - 16 || (!data && bytes)) return 0;
    memset(dst, 0, RW_MAX);
    put32(dst, 8U + bytes);
    put32(dst + 4, RW_COMMAND);
    put32(dst + 8, id);
    put32(dst + 12, bytes);
    if (bytes) memcpy(dst + 16, data, bytes);
    return (uint16_t)(16 + bytes);
}

bool rw_decode(Packet *packet, const uint8_t *frame, uint16_t bytes)
{
    if (bytes < 8 || bytes > RW_MAX) return false;
    uint32_t len = get32(frame);
    if (len > bytes - 8U) return false;
    *packet = (Packet){.type = get32(frame + 4)};
    if (packet->type == RW_ETH) {
        if (len < 14) return false;
        packet->length = len;
        packet->data = frame + 8;
    } else if (packet->type == RW_REPLY || packet->type == RW_EVENT) {
        if (len < 12 || get32(frame + 12) > len - 12U) return false;
        packet->command = get32(frame + 8);
        packet->result = (int32_t)get32(frame + 16);
        packet->data = frame + 20;
        packet->length = get32(frame + 12);
    }
    return true;
}

bool rw_join_data(uint8_t *dst, const char *ssid, const char *pass)
{
    /* Legacy 32-byte passphrase field includes the terminal zero. */
    size_t n = strlen(ssid), k = strlen(pass);
    if (n == 0 || n > 32 || k < 8 || k > 31) return false;
    memset(dst, 0, RW_JOIN_SIZE);
    put32(dst, 0x00400004);     /* WPA2 AES PSK */
    put32(dst + 4, 1);         /* 2.4 GHz */
    put16(dst + 12, 0xffff);   /* any channel */
    dst[16] = (uint8_t)n;
    memcpy(dst + 17, ssid, n);
    memcpy(dst + 60, pass, k);
    return true;
}
