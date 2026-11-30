#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include <stdbool.h>
#include <stdint.h>

/* Everything the home screen shows, apart from the clock */
typedef struct {
    bool     primary_floor;    /* the floor sensor is the primary one, otherwise the ambient sensor */
    bool     sensor_ok;        /* primary sensor, shown large. false: its temperature is unknown */
    float    temperature;
    bool     alt_ok;           /* the other sensor, shown small */
    float    alt_temperature;
    bool     humidity_ok;
    float    humidity;
    float    setpoint;
    bool     heating;
    bool     away;
    bool     override_active;
    uint32_t override_remaining_s;
    bool     time_valid;   /* false: the clock is not set, so the schedule is not used */
    int      wifi_rssi;    /* 0: not connected */
} ui_homescreen_status_t;

/* Call while holding the LVGL mutex. Only redraws what changed. */
void ui_homescreen_update(const ui_homescreen_status_t *st);

/* Knob and button on the home screen. Called in the LVGL task with the LVGL mutex held: the callbacks
   must only pass the request on. The application updates the screen. */
typedef struct {
    void (*adjust_set_temp)(float delta);
    void (*toggle_away)(void);
} ui_homescreen_callbacks_t;

void ui_homescreen_register_callbacks(const ui_homescreen_callbacks_t *cbs);
void ui_homescreen_request_adjust(float delta);
void ui_homescreen_request_toggle_away(void);

#ifdef __cplusplus
}
#endif
