#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include <stdbool.h>

/* All functions must be called while holding the LVGL mutex. */
void ui_homescreen_set_current_temp(float temp_c);
void ui_homescreen_set_humidity(float rh);
void ui_homescreen_set_set_temp(float temp_c);
void ui_homescreen_adjust_set_temp(float delta);
void ui_homescreen_set_heating(bool on);
void ui_homescreen_set_away(bool away);
void ui_homescreen_toggle_away(void);
void ui_homescreen_set_wifi_rssi(int rssi);

#ifdef __cplusplus
}
#endif
