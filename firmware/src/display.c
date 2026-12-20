#include "display.h"
#include "lcd.h"
#include "health.h"
#include <stdio.h>

#define BACK    0x08e5
#define MUTED   0x9db9
#define AQUA    0x5f78
#define AMBER   0xff07
#define CORAL   0xfacb
#define RULE    0x226b

static void label(unsigned x, unsigned y, const char *text)
{
    lcd_draw_string(x, y, text, LCD_FONT_16, MUTED, BACK);
}

/* The header shows the restart notice in place of the title until LEFT. */
static void title(bool restarted)
{
    const char *notice = restarted ? health_notice() : NULL;
    lcd_fill_rect(8, 6, 170, 26, BACK);
    if (notice) lcd_draw_string(8, 11, notice, LCD_FONT_16, AMBER, BACK);
    else lcd_draw_string(8, 6, "Room monitor", LCD_FONT_24, LCD_WHITE, BACK);
}

void display_init(void)
{
    lcd_clear(BACK);
    title(false);
    lcd_fill_rect(8, 35, 224, 1, RULE);
    label(8, 44, "TEMP / C");
    label(128, 44, "HUMIDITY / %");
    label(8, 103, "LIGHT / lx");
    label(128, 103, "PROX / raw");
    lcd_fill_rect(8, 150, 224, 1, RULE);
    label(8, 158, "Mic");
    label(8, 216, "LEFT Mute     RIGHT Test");
}

static void tenths(unsigned x, int value, bool valid, bool alert)
{
    char field[12] = "  --  ";
    if (valid) {
        int n = value < 0 ? -value : value;
        char number[10];
        snprintf(number, sizeof number, "%s%d.%d", value < 0 ? "-" : "", n / 10, n % 10);
        snprintf(field, sizeof field, "%-6s", number);
    }
    lcd_draw_string(x, 63, field, LCD_FONT_32, !valid ? CORAL : alert ? AMBER : AQUA, BACK);
}

static void integer(unsigned x, unsigned value, bool valid)
{
    char field[12] = "  --  ";
    if (valid) snprintf(field, sizeof field, "%-6u", value);
    lcd_draw_string(x, 121, field, LCD_FONT_24, valid ? LCD_WHITE : CORAL, BACK);
}

void display_update(const Snapshot *view)
{
    const Monitor *m = &view->monitor;
    const Sample *s = &m->sample;
    static bool restart_shown;
    if (view->restarted != restart_shown) {
        restart_shown = view->restarted;
        title(restart_shown);
    }
    char net[8];
    snprintf(net, sizeof net, "%6s", network_name(view->network));
    lcd_draw_string(184, 11, net, LCD_FONT_16, view->network == NET_LAN ? AQUA : AMBER, BACK);
    tenths(8, s->temp_dC, s->valid & CLIMATE, m->active & TEMP_ALERT);
    tenths(128, s->humidity_dPct, s->valid & CLIMATE, m->active & RH_ALERT);
    integer(8, s->lux, s->valid & LIGHT);
    integer(128, s->proximity, s->valid & PROXIMITY);
    const char *pose = !(s->valid & MOTION) ? "IMU fault" :
                       (m->active & TILT_ALERT) ? "Tilted   " : "No tilt  ";
    lcd_draw_string(158, 158, pose, LCD_FONT_16, LCD_WHITE, BACK);
    char mic[16];
    snprintf(mic, sizeof mic, "%-12s", audio_name(view->audio.state));
    lcd_draw_string(40, 158, mic, LCD_FONT_16, view->audio.state > MIC_OK ? CORAL : AQUA, BACK);

    const char *state;
    uint16_t color = CORAL;
    if (m->active & CRY_ALERT) {
        state = (m->acknowledged & CRY_ALERT) ? "Cry alert muted" : "Possible cry";
        if ((m->acknowledged & CRY_ALERT) && (m->active & ~m->acknowledged)) state = "Check readings";
    } else if (m->stale) state = "No fresh readings";
    else if (!m->received) { state = "Reading sensors"; color = MUTED; }
    else if (m->active & ~m->acknowledged) {
        state = monitor_missing(m) ? "Alert + fault" : "Check readings";
        color = AMBER;
    } else if (monitor_missing(m)) state = "Sensor fault";
    else if (m->active) { state = "Alert muted"; color = AMBER; }
    else if (view->audio.state > MIC_OK) state = "Check microphone";
    else if (view->audio.state == MIC_STARTING) { state = "Starting mic"; color = MUTED; }
    else { state = "Sensors online"; color = AQUA; }
    if (view->testing) { state = "Alarm test"; color = AMBER; }
    char line[20];
    snprintf(line, sizeof line, "%-18s", state);
    lcd_draw_string(8, 182, line, LCD_FONT_24, color, BACK);
}
