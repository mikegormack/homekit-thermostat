#include "../ui.h"
#include "ui_homescreen.h"
#include <time.h>
#include <stdbool.h>
#include <stdio.h>

/*
 * Thermostat homescreen layout (471x466 AMOLED, black bg):
 *
 *   ┌─────────────────────────────────────────────┐
 *   │  Mon 01 Jan  12:34               ▊ WiFi    │  ← LV_FONT_DEFAULT, top
 *   │                                             │
 *   │              22.5°C                         │  ← montserrat_48, center-45
 *   │                                             │
 *   │            ↑ Set 21.0°C                     │  ← montserrat_32, center+45
 *   │                                             │
 *   │   ⚠ HEAT                    ⌂ HOME         │  ← LV_FONT_DEFAULT, bottom
 *   └─────────────────────────────────────────────┘
 *
 * Knob left/right: adjusts set-point ±0.5°C (handled in ui.c)
 * Button short press: toggles home/away (handled in ui.c)
 * Button long press: enters WiFi provisioning if not connected
 */

static lv_obj_t *s_datetime_lbl  = NULL;
static lv_obj_t *s_wifi_lbl      = NULL;
static lv_obj_t *s_curr_temp_lbl = NULL;
static lv_obj_t *s_humidity_lbl  = NULL;
static lv_obj_t *s_set_temp_lbl  = NULL;
static lv_obj_t *s_heat_lbl      = NULL;
static lv_obj_t *s_mode_lbl      = NULL;

static float s_current_temp = 0.0f;
static float s_set_temp     = 21.0f;
static bool  s_heating      = false;
static bool  s_away         = false;

static void update_heat_label(void)
{
    if (s_heating) {
        lv_label_set_text(s_heat_lbl, LV_SYMBOL_WARNING " HEAT");
        lv_obj_set_style_text_color(s_heat_lbl, lv_color_hex(0xFF5500), 0);
    } else {
        lv_label_set_text(s_heat_lbl, LV_SYMBOL_WARNING " HEAT");
        lv_obj_set_style_text_color(s_heat_lbl, lv_color_hex(0x404040), 0);
    }
}

static void update_mode_label(void)
{
    if (s_away) {
        lv_label_set_text(s_mode_lbl, LV_SYMBOL_GPS " AWAY");
        lv_obj_set_style_text_color(s_mode_lbl, lv_color_hex(0x00BFFF), 0);
    } else {
        lv_label_set_text(s_mode_lbl, LV_SYMBOL_HOME " HOME");
        lv_obj_set_style_text_color(s_mode_lbl, lv_color_hex(0xFFFFFF), 0);
    }
}

static void tick_cb(lv_timer_t *timer)
{
    (void)timer;
    if (!s_datetime_lbl) return;
    time_t    now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    char buf[32];
    strftime(buf, sizeof(buf), "%a %d %b  %H:%M", &t);
    lv_label_set_text(s_datetime_lbl, buf);
}

/* ---- Public update API ---- */

void ui_homescreen_set_current_temp(float temp_c)
{
    s_current_temp = temp_c;
    if (!s_curr_temp_lbl) return;
    char buf[16];
    snprintf(buf, sizeof(buf), "%.1f\xC2\xB0""C", temp_c);
    lv_label_set_text(s_curr_temp_lbl, buf);
}

void ui_homescreen_set_humidity(float rh)
{
    if (!s_humidity_lbl) return;
    char buf[16];
    snprintf(buf, sizeof(buf), "%.0f%% RH", rh);
    lv_label_set_text(s_humidity_lbl, buf);
}

void ui_homescreen_set_set_temp(float temp_c)
{
    s_set_temp = temp_c;
    if (!s_set_temp_lbl) return;
    char buf[24];
    snprintf(buf, sizeof(buf), LV_SYMBOL_UP " %.1f\xC2\xB0""C", temp_c);
    lv_label_set_text(s_set_temp_lbl, buf);
}

void ui_homescreen_adjust_set_temp(float delta)
{
    s_set_temp += delta;
    if (s_set_temp < 5.0f)  s_set_temp = 5.0f;
    if (s_set_temp > 35.0f) s_set_temp = 35.0f;
    if (!s_set_temp_lbl) return;
    char buf[24];
    snprintf(buf, sizeof(buf), LV_SYMBOL_UP " %.1f\xC2\xB0""C", s_set_temp);
    lv_label_set_text(s_set_temp_lbl, buf);
}

void ui_homescreen_set_heating(bool on)
{
    s_heating = on;
    if (s_heat_lbl) update_heat_label();
}

void ui_homescreen_set_away(bool away)
{
    s_away = away;
    if (s_mode_lbl) update_mode_label();
}

void ui_homescreen_toggle_away(void)
{
    ui_homescreen_set_away(!s_away);
}

void ui_homescreen_set_wifi_rssi(int rssi)
{
    if (!s_wifi_lbl) return;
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
    lv_obj_set_style_text_color(s_wifi_lbl, lv_color_hex(color), 0);
}

/* ---- Screen init ---- */

void ui_Screen1_screen_init(void)
{
    ui_Screen1 = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(ui_Screen1, lv_color_black(), 0);
    lv_obj_clear_flag(ui_Screen1, LV_OBJ_FLAG_SCROLLABLE);

    /* Date/time — top-centre, small */
    s_datetime_lbl = lv_label_create(ui_Screen1);
    lv_obj_set_style_text_color(s_datetime_lbl, lv_color_hex(0xAAAAAA), 0);
    lv_obj_align(s_datetime_lbl, LV_ALIGN_TOP_MID, -20, 22);
    lv_label_set_text(s_datetime_lbl, "--- -- ---  --:--");

    /* WiFi signal strength — top right, colour-coded */
    s_wifi_lbl = lv_label_create(ui_Screen1);
    lv_obj_set_style_text_color(s_wifi_lbl, lv_color_hex(0x444444), 0);
    lv_obj_align(s_wifi_lbl, LV_ALIGN_TOP_RIGHT, -22, 22);
    lv_label_set_text(s_wifi_lbl, LV_SYMBOL_WIFI);

    /* Current temperature — large, above centre */
    s_curr_temp_lbl = lv_label_create(ui_Screen1);
    lv_obj_set_style_text_color(s_curr_temp_lbl, lv_color_white(), 0);
    lv_obj_set_style_text_font(s_curr_temp_lbl, &lv_font_montserrat_48, 0);
    lv_obj_align(s_curr_temp_lbl, LV_ALIGN_CENTER, 0, -45);
    lv_label_set_text(s_curr_temp_lbl, "--.-\xC2\xB0""C");

    /* Humidity — small, centre between temp and set-point */
    s_humidity_lbl = lv_label_create(ui_Screen1);
    lv_obj_set_style_text_color(s_humidity_lbl, lv_color_hex(0x00BFFF), 0);
    lv_obj_set_style_text_font(s_humidity_lbl, &lv_font_montserrat_16, 0);
    lv_obj_align(s_humidity_lbl, LV_ALIGN_CENTER, 0, 0);
    lv_label_set_text(s_humidity_lbl, "--%  RH");

    /* Set-point temperature — medium, below centre */
    s_set_temp_lbl = lv_label_create(ui_Screen1);
    lv_obj_set_style_text_color(s_set_temp_lbl, lv_color_hex(0x888888), 0);
    lv_obj_set_style_text_font(s_set_temp_lbl, &lv_font_montserrat_32, 0);
    lv_obj_align(s_set_temp_lbl, LV_ALIGN_CENTER, 0, 45);
    lv_label_set_text(s_set_temp_lbl, LV_SYMBOL_UP " --.-\xC2\xB0""C");

    /* Heating on/off indicator — bottom left */
    s_heat_lbl = lv_label_create(ui_Screen1);
    lv_obj_align(s_heat_lbl, LV_ALIGN_BOTTOM_LEFT, 38, -30);
    update_heat_label();

    /* Home / Away mode indicator — bottom right */
    s_mode_lbl = lv_label_create(ui_Screen1);
    lv_obj_align(s_mode_lbl, LV_ALIGN_BOTTOM_RIGHT, -38, -30);
    update_mode_label();

    /* 1-second timer keeps clock current */
    lv_timer_create(tick_cb, 1000, NULL);
    tick_cb(NULL);
}
