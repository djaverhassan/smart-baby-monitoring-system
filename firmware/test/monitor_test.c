/* Return the failing source line, or zero. This also runs on a host C compiler. */
#include "monitor.h"
#include "rw007.h"
#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

int main(void)
{
    Sample s = {0};
    const uint8_t room[] = {0x18, 0x80, 0, 6, 0, 0, 0x23};
    CHECK(decode_aht21(&s, room));
    CHECK(s.valid == CLIMATE && s.temp_dC == 250 && s.humidity_dPct == 500);
    const uint8_t corrupt[] = {0x18, 0x80, 0, 7, 0, 0, 0x23};
    const uint8_t busy[] = {0x98, 0x80, 0, 6, 0, 0, 0xcf};
    const uint8_t uncalibrated[] = {0x10, 0x80, 0, 6, 0, 0, 0xf9};
    CHECK(!decode_aht21(&s, corrupt) && !(s.valid & CLIMATE));
    CHECK(!decode_aht21(&s, busy));
    CHECK(!decode_aht21(&s, uncalibrated));
    const uint8_t cold[] = {0x18, 0x60, 0, 0x33, 0, 0, 0x1b};
    CHECK(decode_aht21(&s, cold) && s.temp_dC == -125 && s.humidity_dPct == 375);

    const uint8_t light[] = {0xe8, 3, 0x8f, 0xbf};
    decode_ap3216(&s, light);
    CHECK(s.lux == 350 && s.proximity == 1023 && (s.valid & PROXIMITY));
    const uint8_t glare[] = {0, 0, 0x40, 0};
    decode_ap3216(&s, glare);
    CHECK(s.lux == 0 && (s.valid & LIGHT) && !(s.valid & PROXIMITY));
    const uint8_t axes[] = {0xc0, 0, 0x20, 0, 0x10, 0};
    decode_icm(&s, axes);
    CHECK(s.x_mg == -1000 && s.y_mg == 500 && s.z_mg == 250);

    Monitor m = {0};
    s = (Sample){.valid = ALL_READINGS, .ms = 1000, .temp_dC = 350, .humidity_dPct = 800};
    monitor_accept(&m, &s);
    CHECK(!m.active && !monitor_missing(&m));
    s.temp_dC = 351;
    monitor_accept(&m, &s);
    CHECK(!m.active);
    s.valid &= ~CLIMATE;
    monitor_accept(&m, &s);
    CHECK(!m.active && monitor_missing(&m) == CLIMATE);
    s.valid = ALL_READINGS;
    monitor_accept(&m, &s);
    CHECK(!m.active);
    monitor_accept(&m, &s);
    CHECK(m.active == TEMP_ALERT);
    monitor_ack(&m);
    CHECK(m.acknowledged == TEMP_ALERT);
    s.x_mg = -600;
    monitor_accept(&m, &s);
    monitor_accept(&m, &s);
    CHECK((m.active & ~m.acknowledged) == TILT_ALERT);
    s.temp_dC = 265;
    s.x_mg = 0;
    monitor_accept(&m, &s);
    CHECK(!m.active && !m.acknowledged);
    s.humidity_dPct = 810;
    s.ms = UINT32_MAX - 1000;
    monitor_accept(&m, &s);
    monitor_accept(&m, &s);
    CHECK(m.active == RH_ALERT);
    monitor_tick(&m, 1999);
    CHECK(!m.stale);
    monitor_tick(&m, 2000);
    CHECK(m.stale && !m.active && monitor_missing(&m) == ALL_READINGS);
    s.ms = 3000;
    monitor_accept(&m, &s);
    CHECK(!m.stale && !m.active && !monitor_missing(&m));
    monitor_cry(&m, true);
    monitor_ack(&m);
    monitor_accept(&m, &s);
    CHECK(m.active == (CRY_ALERT | RH_ALERT) && m.acknowledged == CRY_ALERT);
    monitor_tick(&m, 6100);
    CHECK(m.stale && m.active == CRY_ALERT && m.acknowledged == CRY_ALERT);
    monitor_cry(&m, false);
    monitor_cry(&m, true);
    CHECK(m.active == CRY_ALERT && !m.acknowledged);

    /* Reject bad phases, stale sequences and bogus lengths before any copy. */
    uint8_t h[16] = {0,0x41,0,0,0x34,0x12,24,0,0xfe,0xdc,0xba,0x98,0x76,0x54,0x32,0x10};
    uint16_t length;
    bool ready;
    CHECK(rw_response(h, 4, 0x1234, &length, &ready) && length == 24 && ready);
    CHECK(!rw_response(h, 3, 0x1234, &length, &ready));
    CHECK(!rw_response(h, 4, 0x1233, &length, &ready));
    h[7] = 6;
    CHECK(!rw_response(h, 4, 0x1234, &length, &ready));
    uint8_t f[24] = {16,0,0,0,5,0,0,0,5,0,0,0,4,0,0,0,0,0,0,0,'2','.','1',0};
    Packet packet;
    CHECK(rw_decode(&packet, f, sizeof f) && packet.type == RW_REPLY &&
          packet.command == RW_VERSION && packet.length == 4 && packet.data[2] == '1');
    CHECK(!rw_decode(&packet, f, sizeof f - 1));
    f[12] = 255;
    CHECK(!rw_decode(&packet, f, sizeof f));
    uint8_t join[RW_JOIN_SIZE];
    CHECK(!rw_join_data(join, "", "abcdefgh"));
    CHECK(!rw_join_data(join, "Lab", "short"));
    CHECK(!rw_join_data(join, "Lab", "12345678901234567890123456789012"));
    CHECK(rw_join_data(join, "Lab", "abcdefgh") && join[16] == 3 &&
          join[17] == 'L' && join[60] == 'a' && join[68] == 0);
    return 0;
}
