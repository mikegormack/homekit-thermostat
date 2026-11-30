#include "../ui.h"
#include "ui_homescreen.h"
#include "ui_home_fonts.h"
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
 *
 *           (primary sensor) Set 21.0°C
 *
 *          (flame)  (mode)  (source)
 *                 until 14:30
 *
 * The large temperature is that of the primary sensor, which the heating follows.
 * sensor: thermometer = ambient, heat above a slab = floor
 * flame:  lit while the heating is on
 * mode:   house = home, walking person = away
 * source: calendar = follows the schedule, hand = override
 * The line below says when the override ends, or what is wrong.
 *
 * Knob left/right: adjusts set-point ±0.5°C (handled in ui.c)
 * Button short press: toggles home/away (handled in ui.c)
 * Button long press: opens the settings menu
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

/* The whole degrees end at X_INT (2 digits fit to the left of it), the rest starts after it */
#define X_INT    238
#define X_SIDE   336
#define Y_TEMP   128
#define Y_DROP   128
#define Y_ALT    183
#define Y_WIFI   228
#define ICON_Y   326
#define ICON_GAP 84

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
static lv_obj_t *s_set;
static lv_obj_t *s_flame_outer;
static lv_obj_t *s_flame_inner;
static lv_obj_t *s_mode;
static lv_obj_t *s_source;
static lv_obj_t *s_note;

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

static void show_note(const ui_homescreen_status_t *st)
{
    char     text[32] = "";
    uint32_t color    = COL_DIM;

    if (!st->sensor_ok) {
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
    } else if (!st->time_valid) {
        snprintf(text, sizeof(text), "Clock not set");
    }
    set_text(s_note, text);
    set_color(s_note, color);
}

void ui_homescreen_update(const ui_homescreen_status_t *st)
{
    if (!s_note) return;  /* the screen does not exist yet */

    show_temperature(st);
    show_wifi(st->wifi_rssi);

    char set[32];
    snprintf(set, sizeof(set), "%s Set %.1f" DEGREE_C, st->primary_floor ? UI_ICON_FLOOR : UI_ICON_AMBIENT,
             st->setpoint);
    set_text(s_set, set);

    set_color(s_flame_outer, st->heating ? COL_FLAME_OUTER : COL_OFF);
    set_color(s_flame_inner, st->heating ? COL_FLAME_INNER : 0x000000);

    set_text(s_mode, st->away ? UI_ICON_AWAY : UI_ICON_HOME);
    set_color(s_mode, st->away ? COL_AWAY : COL_HOME);

    set_text(s_source, st->override_active ? UI_ICON_OVERRIDE : UI_ICON_SCHEDULE);
    set_color(s_source, st->override_active ? COL_OVERRIDE : st->time_valid ? COL_SCHEDULE : COL_OFF);

    show_note(st);
}

/* ---- Knob / button requests ---- */

static ui_homescreen_callbacks_t s_cbs;

void ui_homescreen_register_callbacks(const ui_homescreen_callbacks_t *cbs)
{
    s_cbs = *cbs;
}

void ui_homescreen_request_adjust(float delta)
{
    if (s_cbs.adjust_set_temp) s_cbs.adjust_set_temp(delta);
}

void ui_homescreen_request_toggle_away(void)
{
    if (s_cbs.toggle_away) s_cbs.toggle_away();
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
    s_humidity   = label(text, COL_TEXT, LV_ALIGN_TOP_LEFT, X_SIDE + 42, Y_DROP + 10, "--%");
    s_alt_icon   = label(&ui_font_sensors, COL_OFF, LV_ALIGN_TOP_LEFT, X_SIDE + 3, Y_ALT, "");
    s_alt        = label(text, COL_OFF, LV_ALIGN_TOP_LEFT, X_SIDE + 42, Y_ALT + 3, "");
    s_wifi       = label(&lv_font_montserrat_32, 0x444444, LV_ALIGN_TOP_LEFT, X_SIDE, Y_WIFI, LV_SYMBOL_WIFI);

    /* a symbol and text in one label, so that they are centred together */
    static lv_font_t set_font;
    set_font          = ui_font_sensors;
    set_font.fallback = &lv_font_montserrat_32;
    s_set             = label(&set_font, COL_DIM, LV_ALIGN_TOP_MID, 0, 276, "");

    s_flame_outer = label(icons, COL_OFF, LV_ALIGN_TOP_MID, -ICON_GAP, ICON_Y, UI_ICON_FLAME_OUTER);
    s_flame_inner = label(icons, 0x000000, LV_ALIGN_TOP_MID, -ICON_GAP, ICON_Y, UI_ICON_FLAME_INNER);
    s_mode        = label(icons, COL_HOME, LV_ALIGN_TOP_MID, 0, ICON_Y, "");
    s_source      = label(icons, COL_SCHEDULE, LV_ALIGN_TOP_MID, ICON_GAP, ICON_Y, "");

    s_note = label(text, COL_DIM, LV_ALIGN_TOP_MID, 0, 390, "");

    /* Keeps the clock current */
    lv_timer_create(tick_cb, 1000, NULL);
    tick_cb(NULL);
}
