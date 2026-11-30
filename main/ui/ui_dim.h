#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include <stdbool.h>

/* Dims the display when the knob, the button and the touch panel have not been used for a while. */

/* Called in the LVGL task with the LVGL mutex held. Register it before ui_init(). */
void ui_dim_register_callback(void (*set_brightness)(int percent));

/* The rest is for ui.c, in the LVGL task */
void ui_dim_init(void);
void ui_dim_keep_awake(void);  /* counts as use */
bool ui_dim_input(void);       /* knob or button used. true: the display was dimmed, this only wakes it */

#ifdef __cplusplus
}
#endif
