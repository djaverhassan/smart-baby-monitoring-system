/* Return the failing source line, or zero. This also runs on a host C compiler. */
#include "monitor.h"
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
    return 0;
}
