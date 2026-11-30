#include "ui_set_bar.h"
#include <math.h>
#include <stdint.h>

#define COL_BAR 0x282828

/* The colour goes round the colour wheel, from blue through violet to red */
#define BAR_SIZE    458
#define BAR_WIDTH   9
#define BAR_START   180  /* degrees clockwise from 3 o'clock */
#define BAR_SPAN    180
#define BAR_MIN     2    /* at the lowest set point: still to be seen */
#define BAR_HUE_MIN 220
#define BAR_HUE_MAX 360

#define LOOK_EMPTY -1

lv_obj_t *ui_set_bar_create(lv_obj_t *screen)
{
    lv_obj_t *bar = lv_arc_create(screen);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, BAR_SIZE, BAR_SIZE);
    lv_obj_center(bar);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_bg_angles(bar, BAR_START, (BAR_START + BAR_SPAN) % 360);
    lv_arc_set_angles(bar, BAR_START, BAR_START + BAR_MIN);
    lv_obj_set_style_arc_width(bar, BAR_WIDTH, LV_PART_MAIN);
    lv_obj_set_style_arc_width(bar, BAR_WIDTH, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(bar, lv_color_hex(COL_BAR), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(bar, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(bar, true, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(bar, true, LV_PART_INDICATOR);
    lv_obj_set_user_data(bar, (void *)(intptr_t)LOOK_EMPTY);
    return bar;
}

void ui_set_bar_show(lv_obj_t *bar, float setpoint, bool empty)
{
    /* in tenths, so that a set point always has the same colour and length */
    int tenths = (int)lroundf((LV_CLAMP(UI_SET_BAR_MIN, setpoint, UI_SET_BAR_MAX) - UI_SET_BAR_MIN) * 10.0f);
    int range  = (int)((UI_SET_BAR_MAX - UI_SET_BAR_MIN) * 10.0f);
    int look   = empty ? LOOK_EMPTY : tenths;
    if (look == (int)(intptr_t)lv_obj_get_user_data(bar)) return;
    lv_obj_set_user_data(bar, (void *)(intptr_t)look);

    lv_obj_set_style_arc_opa(bar, empty ? LV_OPA_TRANSP : LV_OPA_COVER, LV_PART_INDICATOR);
    if (empty) return;

    int len = BAR_MIN + (BAR_SPAN - BAR_MIN) * tenths / range;
    int hue = BAR_HUE_MIN + (BAR_HUE_MAX - BAR_HUE_MIN) * tenths / range;
    lv_obj_set_style_arc_color(bar, lv_color_hsv_to_rgb(hue % 360, 85, 100), LV_PART_INDICATOR);
    lv_arc_set_angles(bar, BAR_START, BAR_START + len);
}
