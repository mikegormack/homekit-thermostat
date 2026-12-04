#include "../ui.h"
#include "ui_menu.h"
#include "ui_home_fonts.h"
#include "ui_set_bar.h"
#include <math.h>
#include "esp_heap_caps.h"
#include "qrcodegen.h"
#include <stdio.h>
#include <string.h>

/*
 * One LVGL screen for all menu pages. The main page is a ring of symbols, the first one at the top, each on a
 * disc in its own colour. The selected one is larger with a white ring around it, and its name is in the
 * middle in the same colour, with its value below it. The knob goes round and round.
 *
 * A list page shows the selected row in the middle, its value below
 * it, and two rows either side:
 *
 *            title
 *          row - 2
 *          row - 1
 *          SELECTED        (
 *           value          (  position
 *          row + 1         (
 *          row + 2
 *            hint
 *
 * The pages where a temperature is set also have the bar of the home screen, which follows the knob.
 *
 * Everything runs in the LVGL task (see ui.c). The layout fits a round 466 px panel.
 */

#define ROWS        5
#define MID         (ROWS / 2)
#define TICK_MS     200
#define IDLE_MS     60000  // without input: back to the home screen, unsaved changes are dropped
#define MESSAGE_MS  2500
#define SAVE_MAX_MS 3000

#define COL_TITLE  0xAAAAAA
#define COL_VALUE  0x00BFFF
#define COL_OFF    0x707070
#define COL_OK     0x00CC00
#define COL_BAD    0xFF5500
#define EDIT_OPEN  "#FFB000 "  // label recolor: the value being changed
#define EDIT_CLOSE "#"
#define DEG_C      "\xC2\xB0""C"

#define FONT_SMALL (&lv_font_montserrat_22)  // smaller ones cannot be read on this display

#define RING_R    182  // from the middle of the screen to the middle of the symbols
#define DISC_SIZE 60
#define DISC_SEL  84   // the selected one
#define HALO      3    // ring around it, and the gap between them
#define HALO_GAP  4

#define COL_SUMMARY 0xDDDDDD  // below the name

#define QR_PX    264  // the QR code of HomeKit, with its white border
#define QR_QUIET 4
#define QR_BYTES LV_CANVAS_BUF_SIZE_INDEXED_1BIT(QR_PX, QR_PX)
#define QR_PALETTE (2 * sizeof(lv_color32_t))  // in front of the pixels

#define MANUAL_SETPOINT 21.0f  // what the manual page starts with
#define MANUAL_MIN      120
#define MANUAL_MIN_MAX  (24 * 60)

#define POS_START 335  // position bar, degrees clockwise from 3 o'clock
#define POS_SPAN  50
#define POS_SIZE  452
#define POS_SIZE_BAR 432  // inside the set point bar

typedef enum {
    PAGE_MAIN,
    PAGE_MANUAL,
    PAGE_MODE,
    PAGE_SCHEDULE,
    PAGE_WINDOW,
    PAGE_TIMEZONE,
    PAGE_SENSOR,
    PAGE_FROST,
    PAGE_FAN,
    PAGE_HOMEKIT,
    PAGE_UNPAIR,  // confirm
    PAGE_WIFI,
    PAGE_SETUP,  // Wi-Fi setup: confirm, because it takes the thermostat offline
    PAGE_INFO,
    PAGE_COUNT
} page_t;

enum {
    MAIN_MANUAL,
    MAIN_MODE,
    MAIN_SCHEDULE,
    MAIN_TIMEZONE,
    MAIN_SENSOR,
    MAIN_FROST,
    MAIN_FAN,
    MAIN_HOMEKIT,
    MAIN_WIFI,
    MAIN_SETUP,
    MAIN_INFO,
    MAIN_COUNT
};
enum { MAN_SETPOINT, MAN_TIME, MAN_START, MAN_STOP, MAN_COUNT };  // stop: only while it is active
enum { FROST_OFF, FROST_ON, FROST_COUNT };
enum { WIN_ENABLED, WIN_START, WIN_END, WIN_SETPOINT, WIN_SAVE, WIN_COUNT };
enum { SETUP_CANCEL, SETUP_START, SETUP_COUNT };
enum { UNPAIR_CANCEL, UNPAIR_REMOVE, UNPAIR_COUNT };

typedef enum { EDIT_NONE, EDIT_FIRST, EDIT_SECOND } edit_t;  // second: the minutes

static const page_t s_parent[PAGE_COUNT] = {
    [PAGE_MAIN] = PAGE_MAIN, [PAGE_MANUAL] = PAGE_MAIN, [PAGE_MODE] = PAGE_MAIN, [PAGE_SCHEDULE] = PAGE_MAIN,
    [PAGE_WINDOW] = PAGE_SCHEDULE, [PAGE_TIMEZONE] = PAGE_MAIN, [PAGE_SENSOR] = PAGE_MAIN, [PAGE_FROST] = PAGE_MAIN, [PAGE_FAN] = PAGE_MAIN,
    [PAGE_HOMEKIT] = PAGE_MAIN, [PAGE_UNPAIR] = PAGE_HOMEKIT, [PAGE_WIFI] = PAGE_MAIN, [PAGE_SETUP] = PAGE_MAIN, [PAGE_INFO] = PAGE_MAIN,
};
static const char *const s_days[UI_MENU_DAYS]  = {"Mon-Fri", "Sat-Sun"};
static const char *const s_sensors[UI_SENSORS] = {"Ambient", "Floor"};
static const char *const s_modes[UI_MODES]     = {"Schedule", "Away", "Off"};
static const char *const s_fan_modes[UI_FAN_MODES] = {"Off", "On", "Auto"};

// name: lighter, to be readable on black
static const struct {
    const char *icon;
    uint32_t    disc, name;
} s_items[MAIN_COUNT] = {
    [MAIN_MANUAL]   = {UI_ICON_MENU_MANUAL, 0xE06C00, 0xFFA040},
    [MAIN_MODE]     = {UI_ICON_MENU_MODE, 0x6E8C00, 0xB4D335},
    [MAIN_SCHEDULE] = {UI_ICON_MENU_SCHEDULE, 0x8B5CF6, 0xB79CFF},
    [MAIN_TIMEZONE] = {UI_ICON_MENU_TIMEZONE, 0x2478E8, 0x6FB1FF},
    [MAIN_SENSOR]   = {UI_ICON_MENU_SENSOR, 0xE53935, 0xFF7B72},
    [MAIN_FROST]    = {UI_ICON_MENU_FROST, 0x2E9BD6, 0x8AD4FF},
    [MAIN_FAN]      = {UI_ICON_MENU_FAN, 0x5A7684, 0xA9C4D1},
    [MAIN_HOMEKIT]  = {UI_ICON_MENU_HOMEKIT, 0xC28A00, 0xFFD24D},
    [MAIN_WIFI]     = {UI_ICON_MENU_WIFI, 0x1E9648, 0x5AD685},
    [MAIN_SETUP]    = {UI_ICON_MENU_WIFI_SETUP, 0x008FA0, 0x4DD0E1},
    [MAIN_INFO]     = {UI_ICON_MENU_INFO, 0xD81B78, 0xFF7AB8},
};

lv_obj_t *ui_menu = NULL;

static lv_obj_t   *s_title = NULL;
static lv_obj_t   *s_row[ROWS];
static lv_obj_t   *s_value = NULL;
static lv_obj_t   *s_head  = NULL;  // text pages
static lv_obj_t   *s_body  = NULL;
static lv_obj_t   *s_hint  = NULL;
static lv_obj_t   *s_qr    = NULL;  // HomeKit
static uint8_t    *s_qr_buf = NULL;
static lv_obj_t   *s_pos   = NULL;
static lv_obj_t   *s_bar   = NULL;  // set point
static lv_obj_t   *s_disc[MAIN_COUNT];  // ring
static lv_obj_t   *s_icon[MAIN_COUNT];
static lv_timer_t *s_tick  = NULL;

static ui_menu_callbacks_t s_cbs;

static page_t   s_page = PAGE_MAIN;
static int      s_sel[PAGE_COUNT];
static uint32_t s_last_input;

static int              s_day, s_idx;  // window being edited
static ui_menu_window_t s_win, s_win_stored, s_win_before;
static edit_t           s_edit;

static float s_man_setpoint, s_man_setpoint_before;  // manual page
static int   s_man_min, s_man_min_before;

static bool        s_saving;
static uint32_t    s_saving_since;
static bool        s_not_stored;  // the last save on this page failed: what it set is in use, but not stored
static const char *s_message;  // shown instead of the hint for a moment
static uint32_t    s_message_color;
static uint32_t    s_message_since;

void ui_menu_register_callbacks(const ui_menu_callbacks_t *cbs)
{
    s_cbs = *cbs;
}

/* ---- Data ---- */

static ui_menu_status_t get_status(void)
{
    ui_menu_status_t st = {0};
    if (s_cbs.get_status) s_cbs.get_status(&st);
    return st;
}

static ui_menu_window_t get_window(int day, int idx)
{
    ui_menu_window_t w = {0};
    if (s_cbs.get_window) s_cbs.get_window(day, idx, &w);
    return w;
}

static wifi_info_t get_wifi(void)
{
    wifi_info_t wi = {0};
    if (s_cbs.get_wifi) s_cbs.get_wifi(&wi);
    return wi;
}

static homekit_status_t get_homekit(void)
{
    homekit_status_t hk = {.state = HOMEKIT_FAILED};
    if (s_cbs.get_homekit) s_cbs.get_homekit(&hk);
    return hk;
}

static int timezone_rows(void)
{
    return s_cbs.timezone_count ? s_cbs.timezone_count() : 0;
}

static const char *timezone_text(int idx)
{
    return s_cbs.timezone_name ? s_cbs.timezone_name(idx) : "";
}

static int timezone_now(void)
{
    return s_cbs.get_timezone ? s_cbs.get_timezone() : 0;
}

static int sensor_now(void)
{
    return s_cbs.get_sensor && s_cbs.get_sensor() == UI_SENSOR_FLOOR ? UI_SENSOR_FLOOR : UI_SENSOR_AMBIENT;
}

static bool sensor_reading(int idx, float *temperature)
{
    return s_cbs.get_reading && s_cbs.get_reading(idx, temperature);
}

static ui_mode_t mode_now(void)
{
    ui_mode_t m = get_status().mode;
    return m < UI_MODES ? m : UI_MODE_SCHEDULE;
}

static ui_fan_mode_t fan_now(void)
{
    ui_fan_mode_t m = get_status().fan_mode;
    return m < UI_FAN_MODES ? m : UI_FAN_OFF;
}

static bool same_window(const ui_menu_window_t *a, const ui_menu_window_t *b)
{
    return a->enabled == b->enabled && a->start_h == b->start_h && a->start_min == b->start_min &&
           a->end_h == b->end_h && a->end_min == b->end_min && a->setpoint == b->setpoint;
}

static int start_minutes(const ui_menu_window_t *w) { return w->start_h * 60 + w->start_min; }
static int end_minutes(const ui_menu_window_t *w) { return w->end_h * 60 + w->end_min; }

static bool window_empty(const ui_menu_window_t *w)
{
    return w->enabled && start_minutes(w) == end_minutes(w);  // would never be active
}

/* ---- Text of the list pages ---- */

static bool is_list(page_t page)
{
    return page != PAGE_WIFI && page != PAGE_INFO && page != PAGE_HOMEKIT;
}

static int row_count(void)
{
    switch (s_page) {
        case PAGE_MAIN:     return MAIN_COUNT;
        case PAGE_MANUAL:   return get_status().override_active ? MAN_COUNT : MAN_STOP;
        case PAGE_MODE:     return UI_MODES;
        case PAGE_FROST:    return FROST_COUNT;
        case PAGE_FAN:      return UI_FAN_MODES;
        case PAGE_SCHEDULE: return UI_MENU_DAYS * UI_MENU_WINDOWS;
        case PAGE_WINDOW:   return WIN_COUNT;
        case PAGE_TIMEZONE: return timezone_rows();
        case PAGE_SENSOR:   return UI_SENSORS;
        case PAGE_SETUP:    return SETUP_COUNT;
        case PAGE_UNPAIR:   return UNPAIR_COUNT;
        default:            return 0;
    }
}

static void title_text(char *buf, size_t len)
{
    switch (s_page) {
        case PAGE_MAIN:     snprintf(buf, len, "Settings"); break;
        case PAGE_MANUAL:   snprintf(buf, len, "Manual"); break;
        case PAGE_MODE:     snprintf(buf, len, "Mode"); break;
        case PAGE_FROST:    snprintf(buf, len, "Frost protection"); break;
        case PAGE_FAN:      snprintf(buf, len, "Fan"); break;
        case PAGE_SCHEDULE: snprintf(buf, len, "Schedule"); break;
        case PAGE_WINDOW:   snprintf(buf, len, "%s %d", s_days[s_day], s_idx + 1); break;
        case PAGE_TIMEZONE: snprintf(buf, len, "Timezone"); break;
        case PAGE_SENSOR:   snprintf(buf, len, "Primary sensor"); break;
        case PAGE_HOMEKIT:  snprintf(buf, len, "HomeKit"); break;
        case PAGE_UNPAIR:   snprintf(buf, len, "HomeKit"); break;
        case PAGE_WIFI:     snprintf(buf, len, "WiFi status"); break;
        case PAGE_SETUP:    snprintf(buf, len, "WiFi setup"); break;
        default:            snprintf(buf, len, "Info"); break;
    }
}

// hh:mm, with the part being edited marked
static void time_text(char *buf, size_t len, const char *name, int h, int min, edit_t edit)
{
    snprintf(buf, len, "%s  %s%02d%s:%s%02d%s", name, edit == EDIT_FIRST ? EDIT_OPEN : "", h,
             edit == EDIT_FIRST ? EDIT_CLOSE : "", edit == EDIT_SECOND ? EDIT_OPEN : "", min,
             edit == EDIT_SECOND ? EDIT_CLOSE : "");
}

static void duration_text(char *buf, size_t len, unsigned min)
{
    if (min < 60)
        snprintf(buf, len, "%u min", min);
    else if (min % 60)
        snprintf(buf, len, "%u h %u min", min / 60, min % 60);
    else
        snprintf(buf, len, "%u h", min / 60);
}

// What is active: "22.5°C for 1 h 45 min"
static void manual_text(char *buf, size_t len, const ui_menu_status_t *st)
{
    char left[32];
    duration_text(left, sizeof(left), (unsigned)((st->override_remaining_s + 59) / 60));
    snprintf(buf, len, "%.1f" DEG_C " for %s", st->setpoint, left);
}

// Below its name on the main page: "Auto, running 12 min"
static void fan_text(char *buf, size_t len)
{
    ui_menu_status_t st = get_status();
    ui_fan_mode_t    m  = fan_now();
    if (m == UI_FAN_AUTO && st.fan_running) {
        char left[32];
        duration_text(left, sizeof(left), (unsigned)((st.fan_remaining_s + 59) / 60));
        snprintf(buf, len, "Auto, running %s", left);
    } else if (m == UI_FAN_AUTO) {
        snprintf(buf, len, "Auto, above %d%%", st.fan_limit);
    } else {
        snprintf(buf, len, "%s", s_fan_modes[m]);
    }
}

static void row_text(int i, char *buf, size_t len)
{
    static const char *const main_rows[MAIN_COUNT] = {
        [MAIN_MANUAL] = "Manual",         [MAIN_MODE] = "Mode",              [MAIN_SCHEDULE] = "Schedule",
        [MAIN_TIMEZONE] = "Timezone",     [MAIN_SENSOR] = "Primary sensor",  [MAIN_FROST] = "Frost protection",
        [MAIN_FAN] = "Fan",               [MAIN_HOMEKIT] = "HomeKit",        [MAIN_WIFI] = "WiFi status",
        [MAIN_SETUP] = "WiFi setup",      [MAIN_INFO] = "Info",
    };
    edit_t edit = (i == s_sel[s_page]) ? s_edit : EDIT_NONE;

    buf[0] = '\0';
    switch (s_page) {
        case PAGE_MAIN:
            snprintf(buf, len, "%s", main_rows[i]);
            break;
        case PAGE_MANUAL: {
            const char *open = edit ? EDIT_OPEN : "", *close = edit ? EDIT_CLOSE : "";
            char        time[32];
            duration_text(time, sizeof(time), (unsigned)s_man_min);
            if (i == MAN_SETPOINT)
                snprintf(buf, len, "Set to  %s%.1f%s" DEG_C, open, s_man_setpoint, close);
            else if (i == MAN_TIME)
                snprintf(buf, len, "For  %s%s%s", open, time, close);
            else if (i == MAN_START)
                snprintf(buf, len, "%s", get_status().override_active ? "Change" : "Start");
            else
                snprintf(buf, len, "Stop");
            break;
        }
        case PAGE_MODE:
            snprintf(buf, len, "%s", s_modes[i]);
            break;
        case PAGE_FROST:
            snprintf(buf, len, "%s", i == FROST_ON ? "On" : "Off");
            break;
        case PAGE_FAN:
            snprintf(buf, len, "%s", s_fan_modes[i]);
            break;
        case PAGE_SCHEDULE:
            snprintf(buf, len, "%s %d", s_days[i / UI_MENU_WINDOWS], i % UI_MENU_WINDOWS + 1);
            break;
        case PAGE_WINDOW:
            switch (i) {
                case WIN_ENABLED:
                    snprintf(buf, len, "Heating time  %s", s_win.enabled ? "on" : "off");
                    break;
                case WIN_START:
                    time_text(buf, len, "Start", s_win.start_h, s_win.start_min, edit);
                    break;
                case WIN_END:
                    time_text(buf, len, "End", s_win.end_h, s_win.end_min, edit);
                    break;
                case WIN_SETPOINT:
                    snprintf(buf, len, "Set to  %s%.1f%s" DEG_C, edit ? EDIT_OPEN : "", s_win.setpoint,
                             edit ? EDIT_CLOSE : "");
                    break;
                default:
                    snprintf(buf, len, "Save");
                    break;
            }
            break;
        case PAGE_TIMEZONE:
            snprintf(buf, len, "%s", timezone_text(i));
            break;
        case PAGE_SENSOR:
            snprintf(buf, len, "%s", s_sensors[i]);
            break;
        case PAGE_SETUP:
            snprintf(buf, len, "%s", i == SETUP_START ? "Start setup" : "Cancel");
            break;
        case PAGE_UNPAIR:
            snprintf(buf, len, "%s", i == UNPAIR_REMOVE ? "Remove pairing" : "Cancel");
            break;
        default:
            break;
    }
}

// Line below the selected row
static void value_text(char *buf, size_t len)
{
    int sel = s_sel[s_page];

    buf[0] = '\0';
    switch (s_page) {
        case PAGE_MAIN:
            if (sel == MAIN_MANUAL) {
                ui_menu_status_t st = get_status();
                if (st.override_active)
                    manual_text(buf, len, &st);
                else
                    snprintf(buf, len, "Not active");
            } else if (sel == MAIN_MODE) {
                snprintf(buf, len, "%s", s_modes[mode_now()]);
            } else if (sel == MAIN_FROST) {
                snprintf(buf, len, "%s", get_status().frost ? "On" : "Off");
            } else if (sel == MAIN_FAN) {
                fan_text(buf, len);
            } else if (sel == MAIN_SCHEDULE) {
                int on = 0;
                for (int d = 0; d < UI_MENU_DAYS; d++)
                    for (int i = 0; i < UI_MENU_WINDOWS; i++)
                        on += get_window(d, i).enabled;
                snprintf(buf, len, on ? "%d of %d heating times on" : "No heating times on", on,
                         UI_MENU_DAYS * UI_MENU_WINDOWS);
            } else if (sel == MAIN_TIMEZONE) {
                snprintf(buf, len, "%s", timezone_text(timezone_now()));
            } else if (sel == MAIN_SENSOR) {
                snprintf(buf, len, "%s", s_sensors[sensor_now()]);
            } else if (sel == MAIN_HOMEKIT) {
                static const char *const states[] = {
                    [HOMEKIT_NO_WIFI] = "Needs WiFi", [HOMEKIT_STARTING] = "Starting",
                    [HOMEKIT_UNPAIRED] = "Not paired", [HOMEKIT_PAIRED] = "Paired",
                    [HOMEKIT_REMOVING] = "Removing the pairing", [HOMEKIT_FAILED] = "Not available",
                };
                snprintf(buf, len, "%s", states[get_homekit().state]);
            } else if (sel == MAIN_WIFI) {
                snprintf(buf, len, "%s", get_wifi().connected ? "Connected" : "Not connected");
            } else if (sel == MAIN_SETUP) {
                snprintf(buf, len, "%s", get_wifi().connected ? "Change the network" : "Connect to a network");
            }
            break;
        case PAGE_MANUAL: {
            static const char *const then[UI_MODES] = {"then back to the schedule", "then away again", "then off again"};
            ui_menu_status_t         st             = get_status();
            if (sel == MAN_START)
                snprintf(buf, len, "%s", then[mode_now()]);
            else if (sel == MAN_STOP)
                manual_text(buf, len, &st);
            break;
        }
        case PAGE_MODE: {
            const char *used = sel == (int)mode_now() ? "In use, " : "";
            if (sel == UI_MODE_SCHEDULE)
                snprintf(buf, len, "%sfollows the heating times", used);
            else if (sel == UI_MODE_AWAY)
                snprintf(buf, len, "%sset to %.1f" DEG_C, used, UI_MENU_AWAY_SETPOINT);
            else if (get_status().frost)
                snprintf(buf, len, "%sfrost protection %.1f" DEG_C, used, UI_MENU_FROST_SETPOINT);
            else
                snprintf(buf, len, "%sno frost protection", used);
            break;
        }
        case PAGE_FAN: {
            ui_menu_status_t st   = get_status();
            const char      *used = sel == (int)fan_now() ? "In use, " : "";
            if (sel == UI_FAN_AUTO)
                snprintf(buf, len, "%sabove %d%% for %d min", used, st.fan_limit, st.fan_minutes);
            else
                snprintf(buf, len, "%s%s", used, sel == UI_FAN_ON ? "runs all the time" : "never runs");
            break;
        }
        case PAGE_FROST: {
            const char *used = (sel == FROST_ON) == get_status().frost ? "In use, " : "";
            if (sel == FROST_ON)
                snprintf(buf, len, "%swhen off: set to %.1f" DEG_C, used, UI_MENU_FROST_SETPOINT);
            else
                snprintf(buf, len, "%swhen off: never heats", used);
            break;
        }
        case PAGE_SCHEDULE: {
            ui_menu_window_t w = get_window(sel / UI_MENU_WINDOWS, sel % UI_MENU_WINDOWS);
            if (w.enabled)
                snprintf(buf, len, "%02d:%02d - %02d:%02d   %.1f" DEG_C, w.start_h, w.start_min, w.end_h, w.end_min,
                         w.setpoint);
            else
                snprintf(buf, len, "Off");
            break;
        }
        case PAGE_WINDOW:
            if (sel == WIN_END && end_minutes(&s_win) < start_minutes(&s_win))
                snprintf(buf, len, "the next day");
            else if (sel == WIN_SAVE && window_empty(&s_win))
                snprintf(buf, len, "Start and end are the same");
            else if (sel == WIN_SAVE && !s_win.enabled)
                snprintf(buf, len, "This heating time is off");
            break;
        case PAGE_TIMEZONE:
            if (sel == timezone_now())
                snprintf(buf, len, "In use");
            break;
        case PAGE_SENSOR: {
            float t;
            bool  used = sel == sensor_now();
            if (sensor_reading(sel, &t))
                snprintf(buf, len, "%s%.1f" DEG_C, used ? "In use, " : "", t);
            else
                snprintf(buf, len, used ? "In use, no reading: heating is off" : "No reading: heating would be off");
            break;
        }
        case PAGE_SETUP:
            snprintf(buf, len, "WiFi goes offline until setup is done");
            break;
        case PAGE_UNPAIR:
            snprintf(buf, len, "From all phones. Then it restarts");
            break;
        default:
            break;
    }
}

static bool row_off(void)
{
    if (s_page == PAGE_WINDOW && s_sel[s_page] == WIN_SAVE)
        return window_empty(&s_win);
    return false;
}

static const char *hint_text(void)
{
    int sel = s_sel[s_page];

    switch (s_page) {
        case PAGE_MAIN:
            return "Press: open\nHold: home";
        case PAGE_MANUAL:
            if (s_edit != EDIT_NONE)
                return sel == MAN_SETPOINT ? "Turn to change\nPress for the time" : "Turn to change\nPress when done";
            if (sel == MAN_START)
                return get_status().override_active ? "Press to change\nHold to go back" : "Press to start\nHold to go back";
            return sel == MAN_STOP ? "Press to stop\nHold to go back" : "Press to change\nHold to go back";
        case PAGE_WINDOW:
            if (s_edit == EDIT_FIRST && sel != WIN_SETPOINT)
                return "Turn to set the hour\nPress for minutes";
            if (s_edit == EDIT_SECOND)
                return "Turn to set the minutes\nPress when done";
            if (s_edit != EDIT_NONE)
                return "Turn to change\nPress when done";
            if (row_off())
                return "Hold to go back";
            if (same_window(&s_win, &s_win_stored))
                return sel == WIN_SAVE ? "Nothing changed\nHold to go back" : "Press to change\nHold to go back";
            return sel == WIN_SAVE ? "Press to save\nHold to discard" : "Press to change\nHold to discard";
        case PAGE_HOMEKIT: {
            homekit_state_t state = get_homekit().state;
            return state == HOMEKIT_PAIRED     ? "Press to remove pairing\nHold to go back"
                   : state == HOMEKIT_UNPAIRED ? "Scan with the Home app\nPress to go back"
                   : state == HOMEKIT_REMOVING ? ""
                                               : "Press to go back";
        }
        case PAGE_WIFI:
        case PAGE_INFO:
            return "Press to go back";
        default:
            return "Press to select\nHold to go back";
    }
}

/* ---- Text pages ---- */

static void wifi_text(char *head, size_t head_len, uint32_t *color, char *body, size_t body_len)
{
    wifi_info_t wi = get_wifi();
    char        ssid[33];
    ui_copy_ascii(ssid, sizeof(ssid), wi.ssid);

    if (wi.connected) {
        const char *quality = wi.rssi >= -65 ? "excellent" : wi.rssi >= -75 ? "good" : wi.rssi >= -85 ? "fair" : "poor";
        char        signal[48] = "";
        if (wi.rssi)
            snprintf(signal, sizeof(signal), "\n\nSignal %s (%d dBm)", quality, wi.rssi);
        snprintf(head, head_len, "Connected");
        snprintf(body, body_len, "%s\n\nhttp://%s:8080%s", ssid, wi.ip, signal);
        *color = COL_OK;
        return;
    }

    *color = COL_BAD;
    snprintf(head, head_len, "Not connected");
    if (!ssid[0])
        snprintf(body, body_len, "No network has been set up");
    else if (wi.failure == PROV_FAILED_AUTH)
        snprintf(body, body_len, "%s\n\nWrong password", ssid);
    else if (wi.failure == PROV_FAILED_NOT_FOUND)
        snprintf(body, body_len, "%s\n\nNetwork not found", ssid);
    else if (wi.failure == PROV_FAILED_OTHER)
        snprintf(body, body_len, "%s\n\nTrying to connect (reason %u)", ssid, wi.reason);
    else
        snprintf(body, body_len, "%s\n\nTrying to connect", ssid);
}

// code: only next to the QR code. Without that there is room for it in the text.
static void homekit_text(const homekit_status_t *hk, bool qr, char *head, size_t head_len, uint32_t *color, char *body,
                         size_t body_len)
{
    switch (hk->state) {
        case HOMEKIT_NO_WIFI:
            snprintf(head, head_len, "Needs WiFi");
            snprintf(body, body_len, "HomeKit starts when\nWiFi is connected");
            break;
        case HOMEKIT_STARTING:
            snprintf(head, head_len, "Starting");
            break;
        case HOMEKIT_UNPAIRED:
            if (!qr) {
                snprintf(head, head_len, "%s", hk->code);
                snprintf(body, body_len, "Enter this code in the Home app");
            }
            break;
        case HOMEKIT_PAIRED:
            snprintf(head, head_len, "Paired");
            snprintf(body, body_len, "Add more people\nin the Home app");
            *color = COL_OK;
            break;
        case HOMEKIT_REMOVING:
            snprintf(head, head_len, "Removing");
            snprintf(body, body_len, "The thermostat restarts\nin a few seconds");
            break;
        default:
            snprintf(head, head_len, "Not available");
            snprintf(body, body_len, "HomeKit could not start");
            *color = COL_BAD;
            break;
    }
}

static void info_text(char *body, size_t len)
{
    ui_menu_info_t in = {0};
    if (s_cbs.get_info) s_cbs.get_info(&in);

    unsigned d = (unsigned)(in.uptime_s / 86400), h = (unsigned)(in.uptime_s / 3600 % 24);
    unsigned m = (unsigned)(in.uptime_s / 60 % 60);
    char     up[40];
    if (d)
        snprintf(up, sizeof(up), "%u d %u h", d, h);
    else
        snprintf(up, sizeof(up), "%u h %u min", h, m);

    char  sensor[UI_SENSORS][24];
    float t;
    for (int i = 0; i < UI_SENSORS; i++) {
        if (sensor_reading(i, &t))
            snprintf(sensor[i], sizeof(sensor[i]), "%.1f" DEG_C, t);
        else
            snprintf(sensor[i], sizeof(sensor[i]), "no reading");
    }

    snprintf(body, len,
             "Version %s\nBuilt %s\n\nRunning for %s\nLast restart: %s\nFree memory: %u KB\n\n"
             "Ambient sensor: %s\nFloor sensor: %s",
             in.version, in.built, up, in.restart ? in.restart : "", (unsigned)(in.heap_free / 1024),
             sensor[UI_SENSOR_AMBIENT], sensor[UI_SENSOR_FLOOR]);
}

/* ---- Drawing ---- */

// Unchanged text is left alone, so the regular refresh only redraws what moved on
static void set_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0)
        lv_label_set_text(label, text);
}

static void set_color(lv_obj_t *label, uint32_t color)
{
    lv_color_t c = lv_color_hex(color);
    if (lv_obj_get_style_text_color(label, 0).full != c.full)
        lv_obj_set_style_text_color(label, c, 0);
}

static bool draw_qr(const homekit_status_t *hk)
{
    static char shown[sizeof(hk->code)];  // the code of the QR code in the buffer
    bool        show = s_page == PAGE_HOMEKIT && hk->state == HOMEKIT_UNPAIRED && hk->qr && s_qr;

    if (show && strcmp(shown, hk->code) != 0) {
        int size   = qrcodegen_getSize(hk->qr);
        int scale  = QR_PX / (size + 2 * QR_QUIET);
        int origin = (QR_PX - size * scale) / 2;

        strcpy(shown, hk->code);
        for (int y = 0; y < QR_PX; y++) {
            uint8_t *row = s_qr_buf + QR_PALETTE + y * ((QR_PX + 7) / 8);
            for (int x = 0; x < QR_PX; x++) {
                int  mx = x - origin, my = y - origin;
                bool dark = mx >= 0 && my >= 0 && qrcodegen_getModule(hk->qr, mx / scale, my / scale);
                if (dark) row[x / 8] &= ~(0x80 >> x % 8);
                else      row[x / 8] |= 0x80 >> x % 8;
            }
        }
        lv_obj_invalidate(s_qr);
    }
    if (s_qr && show == lv_obj_has_flag(s_qr, LV_OBJ_FLAG_HIDDEN))
        (show ? lv_obj_clear_flag : lv_obj_add_flag)(s_qr, LV_OBJ_FLAG_HIDDEN);
    return show;
}

static void draw_bar(void)
{
    bool show = s_page == PAGE_MANUAL || s_page == PAGE_WINDOW;

    if (show == lv_obj_has_flag(s_bar, LV_OBJ_FLAG_HIDDEN)) {
        (show ? lv_obj_clear_flag : lv_obj_add_flag)(s_bar, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_size(s_pos, show ? POS_SIZE_BAR : POS_SIZE, show ? POS_SIZE_BAR : POS_SIZE);
    }
    if (show)
        ui_set_bar_show(s_bar, s_page == PAGE_MANUAL ? s_man_setpoint : s_win.setpoint, false);
}

static void draw_position(int n)
{
    static int shown_start = -1, shown_len = -1;  // setting it again would redraw all of it, even if unchanged
    int        start = 0, len = 0;

    if (n >= 2) {
        len   = POS_SPAN / n > 5 ? POS_SPAN / n : 5;
        start = POS_START + (POS_SPAN - len) * s_sel[s_page] / (n - 1);
    }
    if (start == shown_start && len == shown_len)
        return;
    shown_start = start;
    shown_len   = len;

    if (len == 0) {
        lv_obj_add_flag(s_pos, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(s_pos, LV_OBJ_FLAG_HIDDEN);
        lv_arc_set_angles(s_pos, start % 360, (start + len) % 360);
    }
}

static void ring_offset(int item, lv_coord_t *x, lv_coord_t *y)
{
    float a = 2 * (float)M_PI * item / MAIN_COUNT;  // clockwise from the top
    *x      = (lv_coord_t)lroundf(RING_R * sinf(a));
    *y      = (lv_coord_t)lroundf(-RING_R * cosf(a));
}

static void draw_ring(bool show)
{
    static uint8_t shown[MAIN_COUNT];  // 0: not drawn yet

    if (show == lv_obj_has_flag(s_disc[0], LV_OBJ_FLAG_HIDDEN)) {
        void (*set)(lv_obj_t *, lv_obj_flag_t) = show ? lv_obj_clear_flag : lv_obj_add_flag;
        for (int i = 0; i < MAIN_COUNT; i++) {
            set(s_disc[i], LV_OBJ_FLAG_HIDDEN);
            set(s_icon[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (!show)
        return;

    for (int i = 0; i < MAIN_COUNT; i++) {
        bool    sel  = i == s_sel[PAGE_MAIN];
        uint8_t look = 1 + sel;
        if (look == shown[i])
            continue;  // setting it again would redraw it
        shown[i] = look;
        lv_obj_set_size(s_disc[i], sel ? DISC_SEL : DISC_SIZE, sel ? DISC_SEL : DISC_SIZE);
        lv_obj_set_style_bg_color(s_disc[i], lv_color_hex(s_items[i].disc), 0);
        lv_obj_set_style_outline_width(s_disc[i], sel ? HALO : 0, 0);
        lv_obj_set_style_outline_color(s_disc[i], lv_color_white(), 0);
        lv_obj_set_style_text_font(s_icon[i], sel ? &ui_font_menu : &ui_font_menu_small, 0);
        set_color(s_icon[i], 0xFFFFFF);
    }
}

static void render(void)
{
    char buf[256];
    bool ring = s_page == PAGE_MAIN;
    bool list = is_list(s_page);
    int  n    = list ? row_count() : 0;

    if (s_page == PAGE_MANUAL && s_sel[PAGE_MANUAL] >= n)
        s_sel[PAGE_MANUAL] = MAN_START;  // it ran out: there is nothing to stop any more

    draw_ring(ring);
    lv_obj_set_y(s_title, ring ? 162 : 36);
    lv_obj_set_y(s_row[MID], ring ? 0 : -12);  // the name: exactly in the middle of the ring
    lv_obj_set_y(s_value, ring ? 38 : 26);
    lv_obj_set_y(s_hint, ring ? 292 : 380);

    title_text(buf, sizeof(buf));
    set_text(s_title, buf);

    if (lv_label_get_recolor(s_row[MID]) != (s_edit != EDIT_NONE))
        lv_label_set_recolor(s_row[MID], s_edit != EDIT_NONE);
    for (int r = 0; r < ROWS; r++) {
        int i  = s_sel[s_page] + r - MID;
        buf[0] = '\0';
        if (list && i >= 0 && i < n && (!ring || r == MID))
            row_text(i, buf, sizeof(buf));
        set_text(s_row[r], buf);
    }
    set_color(s_row[MID], row_off() ? COL_OFF : ring ? s_items[s_sel[PAGE_MAIN]].name : 0xFFFFFF);

    buf[0] = '\0';
    if (list) value_text(buf, sizeof(buf));
    set_text(s_value, buf);
    set_color(s_value, ring ? COL_SUMMARY : COL_VALUE);
    draw_position(ring ? 0 : n);
    draw_bar();

    homekit_status_t hk = get_homekit();
    bool             qr = draw_qr(&hk);

    char     head[32] = "";
    uint32_t color    = 0xFFFFFF;
    buf[0]            = '\0';
    if (s_page == PAGE_HOMEKIT) homekit_text(&hk, qr, head, sizeof(head), &color, buf, sizeof(buf));
    if (qr) snprintf(head, sizeof(head), "%s", hk.code);
    lv_obj_set_y(s_head, qr ? 120 : -60);
    if (s_page == PAGE_WIFI) wifi_text(head, sizeof(head), &color, buf, sizeof(buf));
    if (s_page == PAGE_INFO) info_text(buf, sizeof(buf));
    set_text(s_head, head);
    set_color(s_head, color);
    lv_obj_set_y(s_body, s_page == PAGE_INFO ? 118 : 205);
    set_text(s_body, buf);

    if (s_saving) {
        set_text(s_hint, "Saving");
        set_color(s_hint, 0xFFFFFF);
    } else if (s_message) {
        set_text(s_hint, s_message);
        set_color(s_hint, s_message_color);
    } else {
        set_text(s_hint, hint_text());
        set_color(s_hint, COL_TITLE);
    }
}

static lv_obj_t *add_label(const lv_font_t *font, uint32_t color, lv_coord_t width, lv_align_t align, lv_coord_t y)
{
    lv_obj_t *l = lv_label_create(ui_menu);
    lv_obj_set_width(l, width);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, align, 0, y);
    lv_label_set_text(l, "");
    return l;
}

void ui_menu_screen_init(void)
{
    ui_menu = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(ui_menu, lv_color_black(), 0);
    lv_obj_clear_flag(ui_menu, LV_OBJ_FLAG_SCROLLABLE);

    s_bar = ui_set_bar_create(ui_menu);
    lv_obj_add_flag(s_bar, LV_OBJ_FLAG_HIDDEN);

    s_qr_buf = heap_caps_malloc(QR_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_qr_buf) s_qr_buf = malloc(QR_BYTES);
    if (s_qr_buf) {
        s_qr = lv_canvas_create(ui_menu);
        lv_canvas_set_buffer(s_qr, s_qr_buf, QR_PX, QR_PX, LV_IMG_CF_INDEXED_1BIT);
        lv_canvas_set_palette(s_qr, 0, lv_color_black());
        lv_canvas_set_palette(s_qr, 1, lv_color_white());
        lv_obj_align(s_qr, LV_ALIGN_CENTER, 0, -32);
        lv_obj_add_flag(s_qr, LV_OBJ_FLAG_HIDDEN);
    }

    s_title  = add_label(FONT_SMALL, COL_TITLE, 240, LV_ALIGN_TOP_MID, 36);
    s_row[0] = add_label(FONT_SMALL, 0x808080, 340, LV_ALIGN_CENTER, -122);
    s_row[1] = add_label(&lv_font_montserrat_26, 0xA0A0A0, 390, LV_ALIGN_CENTER, -76);
    s_row[2] = add_label(&lv_font_montserrat_32, 0xFFFFFF, 400, LV_ALIGN_CENTER, -12);
    s_value  = add_label(FONT_SMALL, COL_VALUE, 420, LV_ALIGN_CENTER, 26);
    s_row[3] = add_label(&lv_font_montserrat_26, 0xA0A0A0, 390, LV_ALIGN_CENTER, 76);
    s_row[4] = add_label(FONT_SMALL, 0x808080, 340, LV_ALIGN_CENTER, 120);
    s_head   = add_label(&lv_font_montserrat_32, 0xFFFFFF, 400, LV_ALIGN_CENTER, -60);
    s_body   = add_label(FONT_SMALL, 0xDDDDDD, 400, LV_ALIGN_TOP_MID, 205);
    s_hint   = add_label(FONT_SMALL, COL_TITLE, 310, LV_ALIGN_TOP_MID, 380);

    for (int i = 0; i < MAIN_COUNT; i++) {
        lv_coord_t x, y;
        ring_offset(i, &x, &y);
        s_disc[i] = lv_obj_create(ui_menu);  // the rest of its look: see draw_ring()
        lv_obj_remove_style_all(s_disc[i]);
        lv_obj_set_style_radius(s_disc[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s_disc[i], LV_OPA_COVER, 0);
        lv_obj_set_style_outline_pad(s_disc[i], HALO_GAP, 0);
        lv_obj_clear_flag(s_disc[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_align(s_disc[i], LV_ALIGN_CENTER, x, y);

        s_icon[i] = lv_label_create(ui_menu);
        lv_label_set_text(s_icon[i], s_items[i].icon);
        lv_obj_align(s_icon[i], LV_ALIGN_CENTER, x, y);
    }

    s_pos = lv_arc_create(ui_menu);
    lv_obj_set_size(s_pos, POS_SIZE, POS_SIZE);
    lv_obj_center(s_pos);
    lv_obj_remove_style(s_pos, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(s_pos, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_bg_angles(s_pos, POS_START, (POS_START + POS_SPAN) % 360);
    lv_obj_set_style_arc_width(s_pos, 5, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_pos, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_pos, lv_color_hex(0x303030), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_pos, lv_color_hex(COL_VALUE), LV_PART_INDICATOR);
}

/* ---- Behaviour ---- */

static void leave(void)
{
    if (s_tick) lv_timer_pause(s_tick);
    ui_go_home();
}

static void show_message(const char *text, uint32_t color)
{
    s_message       = text;
    s_message_color = color;
    s_message_since = lv_tick_get();
}

static void save_started(void)
{
    s_saving       = true;
    s_saving_since = lv_tick_get();
}

static void check_save(void)
{
    ui_menu_save_t state = s_cbs.save_state ? s_cbs.save_state() : UI_SAVE_FAILED;
    if (state == UI_SAVE_PENDING && lv_tick_elaps(s_saving_since) < SAVE_MAX_MS)
        return;

    s_saving = false;
    s_not_stored = state != UI_SAVE_OK;
    if (state == UI_SAVE_OK) {
        s_page = s_parent[s_page];
        show_message("Saved", COL_OK);
    } else {
        show_message("Could not be saved\nPress to try again", COL_BAD);
    }
}

static void tick_cb(lv_timer_t *timer)
{
    (void)timer;
    if (s_saving)
        check_save();
    if (s_message && lv_tick_elaps(s_message_since) >= MESSAGE_MS)
        s_message = NULL;
    if (!s_saving && lv_tick_elaps(s_last_input) >= IDLE_MS) {
        leave();
        return;
    }
    render();
}

void ui_menu_enter(bool top)
{
    if (top)
        s_sel[PAGE_MAIN] = 0;
    s_page       = PAGE_MAIN;
    s_edit       = EDIT_NONE;
    s_saving     = false;
    s_message    = NULL;
    s_last_input = lv_tick_get();
    render();

    if (!s_tick) s_tick = lv_timer_create(tick_cb, TICK_MS, NULL);
    lv_timer_resume(s_tick);
}

// false: the input is ignored
static bool input(void)
{
    s_last_input = lv_tick_get();
    if (s_saving)
        return false;
    s_message = NULL;
    return true;
}

static void open_page(page_t page, int sel)
{
    if (page == PAGE_HOMEKIT && s_cbs.open_pairing)
        s_cbs.open_pairing();
    s_page      = page;
    s_sel[page] = sel;
    s_edit      = EDIT_NONE;

    s_not_stored = false;
}

static uint8_t step_hour(uint8_t h, int step)
{
    return (uint8_t)((h + 24 + step) % 24);
}

// To the next or previous multiple of 5 (times from the web page can be in between)
static uint8_t step_minute(uint8_t min, int step)
{
    int m = step > 0 ? (min / 5 + 1) * 5 : ((min + 4) / 5 - 1) * 5;
    return (uint8_t)((m + 60) % 60);
}

static float step_setpoint(float sp, int step)
{
    sp = step > 0 ? floorf(sp * 2 + 0.01f) / 2 + 0.5f : ceilf(sp * 2 - 0.01f) / 2 - 0.5f;
    if (!(sp > UI_MENU_MIN_SETPOINT)) sp = UI_MENU_MIN_SETPOINT;
    if (sp > UI_MENU_MAX_SETPOINT) sp = UI_MENU_MAX_SETPOINT;
    return sp;
}

// Half hours, from 4 h on whole ones. What is left of an override can be in between.
static int step_duration(int min, int step)
{
    if (step > 0)
        min = min < 240 ? (min / 30 + 1) * 30 : (min / 60 + 1) * 60;
    else
        min = min <= 240 ? ((min + 29) / 30 - 1) * 30 : ((min + 59) / 60 - 1) * 60;
    if (min < 30) min = 30;
    return min > MANUAL_MIN_MAX ? MANUAL_MIN_MAX : min;
}

void ui_menu_knob(int step)
{
    if (!input())
        return;
    if (s_edit != EDIT_NONE && s_page == PAGE_MANUAL) {
        if (s_sel[s_page] == MAN_SETPOINT)
            s_man_setpoint = step_setpoint(s_man_setpoint, step);
        else
            s_man_min = step_duration(s_man_min, step);
    } else if (s_edit != EDIT_NONE) {
        bool minutes = s_edit == EDIT_SECOND;
        switch (s_sel[s_page]) {
            case WIN_START:
                if (minutes) s_win.start_min = step_minute(s_win.start_min, step);
                else         s_win.start_h = step_hour(s_win.start_h, step);
                break;
            case WIN_END:
                if (minutes) s_win.end_min = step_minute(s_win.end_min, step);
                else         s_win.end_h = step_hour(s_win.end_h, step);
                break;
            case WIN_SETPOINT:
                s_win.setpoint = step_setpoint(s_win.setpoint, step);
                break;
            default:
                break;
        }
    } else {
        int n = row_count(), sel = s_sel[s_page] + step;
        if (s_page == PAGE_MAIN)
            sel = (sel + n) % n;  // a ring has no end
        if (sel >= 0 && sel < n)
            s_sel[s_page] = sel;
    }
    render();
}

static void edit_manual(int row)
{
    s_sel[PAGE_MANUAL]    = row;
    s_edit                = EDIT_FIRST;
    s_man_setpoint_before = s_man_setpoint;
    s_man_min_before      = s_man_min;
}

static void open_manual(void)
{
    ui_menu_status_t st = get_status();

    if (st.override_active) {
        s_man_setpoint = st.setpoint;
        s_man_min      = (int)((st.override_remaining_s + 59) / 60);
        if (s_man_min < 1) s_man_min = 1;
        if (s_man_min > MANUAL_MIN_MAX) s_man_min = MANUAL_MIN_MAX;
        open_page(PAGE_MANUAL, MAN_STOP);
    } else {
        s_man_setpoint = st.mode == UI_MODE_SCHEDULE && !st.away ? st.setpoint : MANUAL_SETPOINT;
        s_man_min      = MANUAL_MIN;
        open_page(PAGE_MANUAL, MAN_SETPOINT);
        edit_manual(MAN_SETPOINT);
    }
}

// One press after the other: the temperature, the time, start
static void press_manual(void)
{
    bool editing = s_edit != EDIT_NONE;

    switch (s_sel[PAGE_MANUAL]) {
        case MAN_SETPOINT:
            edit_manual(editing ? MAN_TIME : MAN_SETPOINT);
            return;
        case MAN_TIME:
            if (editing) {
                s_edit             = EDIT_NONE;
                s_sel[PAGE_MANUAL] = MAN_START;
            } else {
                edit_manual(MAN_TIME);
            }
            return;
        case MAN_START:
            if (s_cbs.start_manual) s_cbs.start_manual(s_man_setpoint, s_man_min);
            leave();
            return;
        default:
            if (s_cbs.stop_manual) s_cbs.stop_manual();
            leave();
            return;
    }
}

static void press_main(void)
{
    switch (s_sel[PAGE_MAIN]) {
        case MAIN_MANUAL:
            open_manual();
            return;
        case MAIN_MODE:
            open_page(PAGE_MODE, mode_now());
            return;
        case MAIN_FROST:
            open_page(PAGE_FROST, get_status().frost ? FROST_ON : FROST_OFF);
            return;
        case MAIN_FAN:
            open_page(PAGE_FAN, fan_now());
            return;
        case MAIN_SCHEDULE:
            open_page(PAGE_SCHEDULE, 0);
            return;
        case MAIN_TIMEZONE:
            open_page(PAGE_TIMEZONE, timezone_now());
            return;
        case MAIN_SENSOR:
            open_page(PAGE_SENSOR, sensor_now());
            return;
        case MAIN_HOMEKIT:
            open_page(PAGE_HOMEKIT, 0);
            return;
        case MAIN_WIFI:
            open_page(PAGE_WIFI, 0);
            return;
        case MAIN_SETUP:
            if (get_wifi().connected) {
                open_page(PAGE_SETUP, SETUP_CANCEL);
            } else {
                lv_timer_pause(s_tick);
                ui_go_wifi_setup();
            }
            return;
        default:
            open_page(PAGE_INFO, 0);
            return;
    }
}

static void press_window(void)
{
    switch (s_sel[PAGE_WINDOW]) {
        case WIN_ENABLED:
            s_win.enabled = !s_win.enabled;
            return;
        case WIN_START:
        case WIN_END:
        case WIN_SETPOINT:
            if (s_edit == EDIT_NONE) {
                s_win_before = s_win;
                s_edit       = EDIT_FIRST;
            } else if (s_edit == EDIT_FIRST && s_sel[PAGE_WINDOW] != WIN_SETPOINT) {
                s_edit = EDIT_SECOND;
            } else {
                s_edit = EDIT_NONE;
            }
            return;
        default:
            if (window_empty(&s_win))
                return;
            if (same_window(&s_win, &s_win_stored)) {
                s_page = PAGE_SCHEDULE;
                return;
            }
            if (s_cbs.save_window) s_cbs.save_window(s_day, s_idx, &s_win);
            save_started();
            return;
    }
}

void ui_menu_press(void)
{
    if (!input())
        return;
    int sel = s_sel[s_page];
    switch (s_page) {
        case PAGE_MAIN:
            press_main();
            break;
        case PAGE_MANUAL:
            press_manual();
            break;
        case PAGE_MODE:
            // Selecting the one in use ends an override
            if (sel == (int)mode_now() && !get_status().override_active && !s_not_stored) {
                s_page = PAGE_MAIN;
            } else {
                if (s_cbs.set_mode) s_cbs.set_mode(sel);
                save_started();
            }
            break;
        case PAGE_FROST:
            if ((sel == FROST_ON) == get_status().frost && !s_not_stored) {
                s_page = PAGE_MAIN;
            } else {
                if (s_cbs.set_frost) s_cbs.set_frost(sel == FROST_ON);
                save_started();
            }
            break;
        case PAGE_FAN:
            if (sel == (int)fan_now() && !s_not_stored) {
                s_page = PAGE_MAIN;
            } else {
                if (s_cbs.set_fan) s_cbs.set_fan(sel);
                save_started();
            }
            break;
        case PAGE_SCHEDULE:
            s_day = sel / UI_MENU_WINDOWS;
            s_idx = sel % UI_MENU_WINDOWS;
            s_win = s_win_stored = get_window(s_day, s_idx);
            open_page(PAGE_WINDOW, 0);
            break;
        case PAGE_WINDOW:
            press_window();
            break;
        case PAGE_TIMEZONE:
            if (sel == timezone_now() && !s_not_stored) {
                s_page = PAGE_MAIN;
            } else {
                if (s_cbs.set_timezone) s_cbs.set_timezone(sel);
                save_started();
            }
            break;
        case PAGE_SENSOR:
            if (sel == sensor_now() && !s_not_stored) {
                s_page = PAGE_MAIN;
            } else {
                if (s_cbs.set_sensor) s_cbs.set_sensor(sel);
                save_started();
            }
            break;
        case PAGE_HOMEKIT: {
            homekit_state_t state = get_homekit().state;
            if (state == HOMEKIT_PAIRED)
                open_page(PAGE_UNPAIR, UNPAIR_CANCEL);
            else if (state != HOMEKIT_REMOVING)
                s_page = PAGE_MAIN;
            break;
        }
        case PAGE_UNPAIR:
            if (sel == UNPAIR_REMOVE && s_cbs.remove_pairing)
                s_cbs.remove_pairing();
            s_page = PAGE_HOMEKIT;
            break;
        case PAGE_SETUP:
            if (sel == SETUP_START) {
                lv_timer_pause(s_tick);
                ui_go_wifi_setup();
            } else {
                s_page = PAGE_MAIN;
            }
            break;
        default:
            s_page = s_parent[s_page];
            break;
    }
    render();
}

void ui_menu_hold(void)
{
    if (!input())
        return;
    if (s_edit != EDIT_NONE) {
        if (s_page == PAGE_MANUAL) {
            s_man_setpoint = s_man_setpoint_before;
            s_man_min      = s_man_min_before;
        } else {
            s_win = s_win_before;
        }
        s_edit = EDIT_NONE;
    } else if (s_page == PAGE_MAIN) {
        leave();
        return;
    } else {
        s_page = s_parent[s_page];
    }
    render();
}
