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
    bool     schedule;     /* the mode is to follow the schedule (when there is no override) */
    bool     off;          /* the thermostat is off */
    bool     frost;        /* setting: frost protection while off */
    bool     fan;          /* the fan is running */
    int      wifi_rssi;    /* 0: not connected */
} ui_homescreen_status_t;

/* Call while holding the LVGL mutex. Only redraws what changed. */
void ui_homescreen_update(const ui_homescreen_status_t *st);

/* The knob was turned or the button pressed. Neither changes anything here, as that happens too easily by
   accident: for a moment the screen says how to open the menu. */
void ui_homescreen_input(void);

#ifdef __cplusplus
}
#endif
