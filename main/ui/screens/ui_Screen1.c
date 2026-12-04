#include "../ui.h"
#include "ui_homescreen.h"
#include "ui_home_fonts.h"
#include "ui_set_bar.h"
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/*
 * Thermostat home screen (471x466 AMOLED, round, black background):
 *
 *                  30 Nov 2026
 *                   Mon 12:44
 *
 *           ██  ██   °C    (drop) 44%
 *           ██  ██         (other sensor) 24.6°
 *           ██  ██ . █     (Wi-Fi)
 *                          (snowflake) (fan)
 *           (primary sensor) Set 21.0°C
 *
 *          (flame)  (mode)  (source)
 *                 until 14:30
 *
 * Around the upper half, from 9 to 3 o'clock, a bar shows the set point: the higher, the longer, and from blue
 * to red. It is empty while the thermostat is off.
 *
 * The large temperature is that of the primary sensor, which the heating follows.
 * sensor: thermometer = ambient, heat above a slab = floor
 * snowflake: frost protection is on (a setting), lit while it heats. Not shown if it is off.
 * fan:    only while the fan runs
 * flame:  lit while the heating is on
 * mode:   house = home, walking person = away, power button = off
 * source: calendar = follows the schedule (dim: does not), hand = override
 * The line below says when the override ends, or what is wrong.
 *
 * Button long press: opens the settings menu. A turn or a short press only shows a hint, see
 * ui_homescreen_input().
 */

#define DEGREE   "\xC2\xB0"
#define DEGREE_C DEGREE "C"

#define COL_TEXT        0xFFFFFF
#define COL_DIM         0xB0B0B0
#define COL_OFF         0x383838
#define COL_FLAME_OUTER 0xFF5A14
#define COL_FLAME_INNER 0xFFC83C
#define COL_DROP        0x1E96FF
#define COL_DROP_SHINE  0xC8E6FF
#define COL_HOME        0xFFFFFF
#define COL_AWAY        0x2FA8FF
#define COL_SCHEDULE    0x7BC043
#define COL_OVERRIDE    0xFFB300
#define COL_FAULT       0xFF4030
#define COL_FROST       0x7FD8FF
#define COL_FROST_IDLE  0x707070
#define COL_FAN         0x4CD9C0

/* The whole degrees end at X_INT (2 digits fit to the left of it), the rest starts after it */
#define X_INT    236
#define X_SIDE   326
#define X_TEXT   (X_SIDE + 41)  /* right of the symbols at the side */
#define Y_TEMP   128
#define Y_DROP   128
#define Y_ALT    183
#define Y_WIFI   219
#define Y_FROST  256
#define Y_SET    290
#define ICON_Y   333
#define ICON_GAP 84

#define HINT_MS 3000

static lv_obj_t *s_bar;
static lv_obj_t *s_date;
static lv_obj_t *s_clock;
static lv_obj_t *s_int;
static lv_obj_t *s_frac;
static lv_obj_t *s_unit;
static lv_obj_t *s_drop;
static lv_obj_t *s_drop_shine;
static lv_obj_t *s_humidity;
static lv_obj_t *s_alt_icon;
static lv_obj_t *s_alt;
static lv_obj_t *s_wifi;
static lv_obj_t *s_frost;
static lv_obj_t *s_set;
static lv_obj_t *s_flame_outer;
static lv_obj_t *s_flame_inner;
static lv_obj_t *s_mode;
static lv_obj_t *s_source;
static lv_obj_t *s_note;
static lv_obj_t *s_fan;

/* Setting the same text or colour again would still redraw it */
static void set_text(lv_obj_t *lbl, const char *text)
{
    if (strcmp(lv_label_get_text(lbl), text) != 0)
        lv_label_set_text(lbl, text);
}

static void set_color(lv_obj_t *lbl, uint32_t color)
{
    lv_color_t c = lv_color_hex(color);
    if (lv_obj_get_style_text_color(lbl, 0).full != c.full)
        lv_obj_set_style_text_color(lbl, c, 0);
}

/* ---- Clock ---- */

static void tick_cb(lv_timer_t *timer)
{
    (void)timer;
    time_t    now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    char date[32] = "", clock[32] = "--:--";
    if (t.tm_year >= 2023 - 1900) {  /* earlier: the clock has not been set yet */
        strftime(date, sizeof(date), "%d %b %Y", &t);
        strftime(clock, sizeof(clock), "%a %H:%M", &t);
    }
    set_text(s_date, date[0] == '0' ? date + 1 : date);
    set_text(s_clock, clock);
}

/* ---- Status ---- */

/* whole: with the sign, "-0" for -0.1...-0.9 */
static void temperature_text(float temperature, char *whole, size_t whole_len, char *frac, size_t frac_len)
{
    int tenths = (int)lroundf(LV_CLAMP(-99.9f, temperature, 99.9f) * 10.0f);
    int size   = LV_ABS(tenths);
    snprintf(whole, whole_len, "%s%d", tenths < 0 ? "-" : "", size / 10);
    snprintf(frac, frac_len, ".%d", size % 10);
}

static void show_temperature(const ui_homescreen_status_t *st)
{
    char whole[16] = "--", frac[16] = "", rh[16] = "--%", alt[40] = "--";

    if (st->sensor_ok)
        temperature_text(st->temperature, whole, sizeof(whole), frac, sizeof(frac));
    if (st->alt_ok) {
        char w[16], f[16];
        temperature_text(st->alt_temperature, w, sizeof(w), f, sizeof(f));
        snprintf(alt, sizeof(alt), "%s%s" DEGREE, w, f);
    }
    if (st->humidity_ok)
        snprintf(rh, sizeof(rh), "%d%%", (int)lroundf(LV_CLAMP(0.0f, st->humidity, 100.0f)));

    set_text(s_int, whole);
    set_text(s_frac, frac);
    set_color(s_int, st->sensor_ok ? COL_TEXT : COL_OFF);
    set_color(s_unit, st->sensor_ok ? COL_TEXT : COL_OFF);
    set_text(s_humidity, rh);
    set_text(s_alt_icon, st->primary_floor ? UI_ICON_AMBIENT : UI_ICON_FLOOR);
    set_text(s_alt, alt);
    set_color(s_alt_icon, st->alt_ok ? COL_DIM : COL_OFF);
    set_color(s_alt, st->alt_ok ? COL_TEXT : COL_OFF);
}

static void show_wifi(int rssi)
{
    uint32_t color;
    if (rssi == 0 || rssi <= -100)
        color = 0x444444;       /* disconnected */
    else if (rssi >= -65)
        color = 0x00CC00;       /* excellent */
    else if (rssi >= -75)
        color = 0xCCCC00;       /* good */
    else if (rssi >= -85)
        color = 0xFF8800;       /* fair */
    else
        color = 0xFF3300;       /* poor */
    set_color(s_wifi, color);
}

static ui_homescreen_status_t s_status;
static bool                   s_status_known;
static bool                   s_hint;
static uint32_t               s_hint_since;

static void show_note(void)
{
    const ui_homescreen_status_t *st = &s_status;

    char     text[32] = "";
    uint32_t color    = COL_DIM;

    if (s_hint) {
        snprintf(text, sizeof(text), "Hold for menu");
        color = COL_TEXT;
    } else if (!s_status_known) {
        text[0] = '\0';
    } else if (!st->sensor_ok) {
        snprintf(text, sizeof(text), "No %s reading", st->primary_floor ? "floor" : "ambient");
        color = COL_FAULT;
    } else if (st->override_active && st->time_valid) {
        /* The remaining time is in whole seconds, so the end moves by a second now and then: keep it
           still, or it could change back and forth between two minutes. */
        static time_t s_end;
        time_t        end = time(NULL) + st->override_remaining_s;
        if (end > s_end + 2 || end < s_end - 2) s_end = end;
        time_t    rounded = s_end + 30;
        struct tm t;
        localtime_r(&rounded, &t);
        strftime(text, sizeof(text), "until %H:%M", &t);
        color = COL_OVERRIDE;
    } else if (st->override_active) {
        unsigned min = (st->override_remaining_s + 59) / 60;
        if (min >= 60)
            snprintf(text, sizeof(text), "for %u h %u min", min / 60, min % 60);
        else
            snprintf(text, sizeof(text), "for %u min", min);
        color = COL_OVERRIDE;
    } else if (!st->time_valid && st->schedule) {
        snprintf(text, sizeof(text), "Clock not set");
    }
    set_text(s_note, text);
    set_color(s_note, color);
}

void ui_homescreen_update(const ui_homescreen_status_t *st)
{
    if (!s_fan) return;  /* the screen does not exist yet */

    s_status       = *st;
    s_status_known = true;

    show_temperature(st);
    show_wifi(st->wifi_rssi);

    char        set[32];
    const char *sensor = st->primary_floor ? UI_ICON_FLOOR : UI_ICON_AMBIENT;
    if (st->off)
        snprintf(set, sizeof(set), "%s Off", sensor);
    else
        snprintf(set, sizeof(set), "%s Set %.1f" DEGREE_C, sensor, st->setpoint);
    set_text(s_set, set);
    ui_set_bar_show(s_bar, st->setpoint, st->off);

    set_text(s_frost, st->frost ? UI_ICON_FROST : "");
    set_color(s_frost, st->off && st->heating ? COL_FROST : COL_FROST_IDLE);
    set_text(s_fan, st->fan ? UI_ICON_FAN : "");

    set_color(s_flame_outer, st->heating ? COL_FLAME_OUTER : COL_OFF);
    set_color(s_flame_inner, st->heating ? COL_FLAME_INNER : 0x000000);

    set_text(s_mode, st->off ? UI_ICON_OFF : st->away ? UI_ICON_AWAY : UI_ICON_HOME);
    set_color(s_mode, st->off ? COL_DIM : st->away ? COL_AWAY : COL_HOME);

    set_text(s_source, st->override_active ? UI_ICON_OVERRIDE : UI_ICON_SCHEDULE);
    set_color(s_source, st->override_active ? COL_OVERRIDE : st->schedule && st->time_valid ? COL_SCHEDULE : COL_OFF);

    show_note();
}

/* ---- Knob and button ---- */

static void hint_cb(lv_timer_t *timer)
{
    (void)timer;
    if (s_hint && lv_tick_elaps(s_hint_since) >= HINT_MS) {
        s_hint = false;
        show_note();
    }
}

void ui_homescreen_input(void)
{
    s_hint       = true;
    s_hint_since = lv_tick_get();
    show_note();
}

/* ---- Screen init ---- */

static lv_obj_t *label(const lv_font_t *font, uint32_t color, lv_align_t align, int x, int y, const char *text)
{
    lv_obj_t *l = lv_label_create(ui_Screen1);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_align(l, align, x, y);
    lv_label_set_text(l, text);
    return l;
}

void ui_Screen1_screen_init(void)
{
    ui_Screen1 = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(ui_Screen1, lv_color_black(), 0);
    lv_obj_clear_flag(ui_Screen1, LV_OBJ_FLAG_SCROLLABLE);

    const lv_font_t *text  = &lv_font_montserrat_26;
    const lv_font_t *icons = &ui_font_icons;

    s_bar = ui_set_bar_create(ui_Screen1);

    s_date  = label(text, COL_DIM, LV_ALIGN_TOP_MID, 0, 40, "");
    s_clock = label(text, COL_TEXT, LV_ALIGN_TOP_MID, 0, 74, "--:--");

    s_int   = label(&ui_font_digits, COL_OFF, LV_ALIGN_TOP_RIGHT, X_INT - LV_HOR_RES, Y_TEMP, "--");
    s_unit  = label(&ui_font_small_digits, COL_OFF, LV_ALIGN_TOP_LEFT, X_INT + 2, Y_TEMP, DEGREE_C);
    /* on the same baseline as the large digits */
    int y_frac = Y_TEMP + (ui_font_digits.line_height - ui_font_digits.base_line) -
                 (ui_font_small_digits.line_height - ui_font_small_digits.base_line);
    s_frac  = label(&ui_font_small_digits, COL_TEXT, LV_ALIGN_TOP_LEFT, X_INT, y_frac, "");

    s_drop       = label(icons, COL_DROP, LV_ALIGN_TOP_LEFT, X_SIDE, Y_DROP, UI_ICON_DROP);
    s_drop_shine = label(icons, COL_DROP_SHINE, LV_ALIGN_TOP_LEFT, X_SIDE, Y_DROP, UI_ICON_DROP_SHINE);
    s_humidity   = label(text, COL_TEXT, LV_ALIGN_TOP_LEFT, X_TEXT, Y_DROP + 10, "--%");
    s_alt_icon   = label(&ui_font_sensors, COL_OFF, LV_ALIGN_TOP_LEFT, X_SIDE + 3, Y_ALT, "");
    s_alt        = label(text, COL_OFF, LV_ALIGN_TOP_LEFT, X_TEXT, Y_ALT + 3, "");
    s_wifi       = label(&lv_font_montserrat_32, 0x444444, LV_ALIGN_TOP_LEFT, X_SIDE, Y_WIFI, LV_SYMBOL_WIFI);
    s_frost      = label(&ui_font_sensors, COL_FROST_IDLE, LV_ALIGN_TOP_LEFT, X_SIDE + 3, Y_FROST, "");

    /* a symbol and text in one label, so that they are centred together */
    static lv_font_t set_font;
    set_font          = ui_font_sensors;
    set_font.fallback = &lv_font_montserrat_32;
    s_set             = label(&set_font, COL_DIM, LV_ALIGN_TOP_MID, 0, Y_SET, "");

    s_flame_outer = label(icons, COL_OFF, LV_ALIGN_TOP_MID, -ICON_GAP, ICON_Y, UI_ICON_FLAME_OUTER);
    s_flame_inner = label(icons, 0x000000, LV_ALIGN_TOP_MID, -ICON_GAP, ICON_Y, UI_ICON_FLAME_INNER);
    s_mode        = label(icons, COL_HOME, LV_ALIGN_TOP_MID, 0, ICON_Y, "");
    s_source      = label(icons, COL_SCHEDULE, LV_ALIGN_TOP_MID, ICON_GAP, ICON_Y, "");

    s_note = label(text, COL_DIM, LV_ALIGN_TOP_MID, 0, 390, "");
    s_fan  = label(&ui_font_sensors, COL_FAN, LV_ALIGN_TOP_LEFT, X_TEXT, Y_FROST, "");  /* last: see the tests */

    /* Keeps the clock current */
    lv_timer_create(tick_cb, 1000, NULL);
    lv_timer_create(hint_cb, 200, NULL);
    tick_cb(NULL);
}
