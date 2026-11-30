#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>
#include "../../wifi_prov_status.h"

extern lv_obj_t *ui_wifi_prov;

typedef struct {
    // start, retry and cancel return at once; the outcome shows up in get_status
    void (*start)(void);
    void (*retry)(void);   // after a failure: new session
    void (*cancel)(void);  // back to the previous network, if any
    void (*get_status)(wifi_prov_status_t *out);
} ui_wifi_callbacks_t;

void ui_wifi_register_callbacks(const ui_wifi_callbacks_t *cbs);

void ui_wifi_prov_screen_init(void);
void ui_wifi_prov_enter(void);
// Button pressed or held while the screen is showing
void ui_wifi_prov_button(void);
void ui_wifi_prov_hold(void);

#ifdef __cplusplus
}
#endif
