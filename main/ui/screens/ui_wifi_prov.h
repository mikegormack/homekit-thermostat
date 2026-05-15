#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>

extern lv_obj_t *ui_wifi_prov;

typedef struct {
    bool (*is_connected)(void);
    bool (*start_provisioning)(uint8_t **out_buf);
    void (*stop_provisioning)(void);
} ui_wifi_callbacks_t;

void ui_wifi_register_callbacks(const ui_wifi_callbacks_t *cbs);
bool ui_wifi_is_connected(void);

void ui_wifi_prov_screen_init(void);
void ui_wifi_prov_enter(void);
void ui_wifi_prov_exit(void);

#ifdef __cplusplus
}
#endif
