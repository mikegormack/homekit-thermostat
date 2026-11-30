#include "ui_dim.h"
#include "lvgl.h"

#define BRIGHT_PERCENT 100
#define DIM_PERCENT    10
#define DIM_AFTER_MS   60000  // as long as the settings menu stays open without input
#define FADE_MS        1000   // only when dimming: it wakes at once
#define TICK_MS        50

static void (*s_set_brightness)(int percent);
static bool s_dimmed;
static int  s_level = -1;  // percent now, -1: not set yet

void ui_dim_register_callback(void (*set_brightness)(int percent))
{
    s_set_brightness = set_brightness;
}

static void set_level(int level)
{
    if (level == s_level)
        return;
    s_level = level;
    if (s_set_brightness) s_set_brightness(level);
}

static void wake(void)
{
    s_dimmed = false;
    set_level(BRIGHT_PERCENT);
}

static void tick_cb(lv_timer_t *timer)
{
    (void)timer;
    const int step = (BRIGHT_PERCENT - DIM_PERCENT + FADE_MS / TICK_MS - 1) / (FADE_MS / TICK_MS);  // rounded up

    // LVGL notes every touch, and ui_dim_input() the knob and the button
    s_dimmed = lv_disp_get_inactive_time(NULL) >= DIM_AFTER_MS;
    if (!s_dimmed)
        wake();
    else
        set_level(s_level - step > DIM_PERCENT ? s_level - step : DIM_PERCENT);
}

void ui_dim_keep_awake(void)
{
    lv_disp_trig_activity(NULL);
}

bool ui_dim_input(void)
{
    bool was_dimmed = s_dimmed;
    ui_dim_keep_awake();
    wake();
    return was_dimmed;
}

void ui_dim_init(void)
{
    ui_dim_input();
    lv_timer_create(tick_cb, TICK_MS, NULL);
}
