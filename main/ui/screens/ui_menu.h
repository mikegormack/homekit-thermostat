#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>
#include "../../wifi_prov_status.h"

// Settings menu, a ring of symbols: hold the button on the home screen to open it. Turn to move or change
// a value, press to select, hold to go back.

#define UI_MENU_DAYS         2  // Mon-Fri, Sat-Sun
#define UI_MENU_WINDOWS      2
#define UI_MENU_MIN_SETPOINT 5.0f
#define UI_MENU_MAX_SETPOINT 35.0f

extern lv_obj_t *ui_menu;

typedef struct {
    bool     override_active;
    uint32_t override_remaining_s;
    float    setpoint;
} ui_menu_status_t;

typedef struct {
    bool    enabled;
    uint8_t start_h, start_min;
    uint8_t end_h, end_min;  // earlier than the start: ends the next day
    float   setpoint;
} ui_menu_window_t;

typedef struct {
    char        version[33];
    char        built[33];
    const char *restart;  // what caused the last restart
    uint32_t    uptime_s;
    uint32_t    heap_free;
} ui_menu_info_t;

typedef enum {
    UI_SENSOR_AMBIENT = 0,
    UI_SENSOR_FLOOR,
    UI_SENSORS
} ui_sensor_t;

typedef enum {
    UI_SAVE_PENDING = 0,
    UI_SAVE_OK,
    UI_SAVE_FAILED,
} ui_menu_save_t;

// Called in the LVGL task with the LVGL mutex held, so they must return at once: changes are only
// passed on, and save_state tells how the last one that is saved went.
typedef struct {
    void (*get_status)(ui_menu_status_t *out);
    void (*resume_schedule)(void);
    void (*get_window)(int day, int idx, ui_menu_window_t *out);
    void (*save_window)(int day, int idx, const ui_menu_window_t *w);
    int (*timezone_count)(void);
    const char *(*timezone_name)(int idx);
    int (*get_timezone)(void);
    void (*set_timezone)(int idx);
    int (*get_sensor)(void);     // the primary sensor, ui_sensor_t
    void (*set_sensor)(int idx);
    bool (*get_reading)(int idx, float *temperature);  // false: no reading
    ui_menu_save_t (*save_state)(void);
    void (*get_wifi)(wifi_info_t *out);
    void (*get_info)(ui_menu_info_t *out);
} ui_menu_callbacks_t;

void ui_menu_register_callbacks(const ui_menu_callbacks_t *cbs);

void ui_menu_screen_init(void);
void ui_menu_enter(bool top);  // top = false: where it was left
void ui_menu_knob(int step);   // +1 = down the list / higher value
void ui_menu_press(void);
void ui_menu_hold(void);

#ifdef __cplusplus
}
#endif
