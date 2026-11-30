#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include "lvgl.h"
#include <stdbool.h>

/* A bar around the upper half of the display, from 9 to 3 o'clock, that shows a set point: the higher, the
   longer, and from blue to red. */

#define UI_SET_BAR_MIN 5.0f  /* the set points at its ends */
#define UI_SET_BAR_MAX 35.0f

lv_obj_t *ui_set_bar_create(lv_obj_t *screen);  /* empty at first */

/* empty: only the track. Only redraws if something changed. */
void ui_set_bar_show(lv_obj_t *bar, float setpoint, bool empty);

#ifdef __cplusplus
}
#endif
