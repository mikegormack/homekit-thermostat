#include "ui.h"
#include "lvgl.h"
#include "ui_helpers.h"
#include "esp_log.h"

#include "iot_knob.h"
#include "iot_button.h"
#include "screens/ui_wifi_prov.h"
#include "screens/ui_homescreen.h"

static const char* TAG = "ui";

extern int   selected_index;
extern char* options[];
extern int   options2[];
extern int   options_max_num;
extern int   HF_number;

// SCREEN: ui_Screen1 (thermostat homescreen)
void      ui_Screen1_screen_init(void);
lv_obj_t* ui_Screen1;

// SCREEN: ui_working
void      ui_working_screen_init(void);
lv_obj_t* ui_working;
lv_obj_t* ui_Label1;
lv_obj_t* ui_Label2;
lv_obj_t* ui_Bar2;
void      ui_event_Button3(lv_event_t* e);
lv_obj_t* ui_Button3;
lv_obj_t* ui_Label4;
lv_obj_t* ui_Spinner3;

// SCREEN: ui_time
void                ui_time_screen_init(void);
lv_obj_t*           ui_time;
lv_obj_t*           ui_Roller1;
lv_obj_t*           ui_Image1;
void                ui_event_Button1(lv_event_t* e);
lv_obj_t*           ui_Button1;
lv_obj_t*           ui_Image6;
void                ui_event_Button7(lv_event_t* e);
lv_obj_t*           ui_Button7;
lv_obj_t*           ui____initial_actions0;
const lv_img_dsc_t* ui_imgset_back[1] = {&ui_img_back111_png};

#if LV_COLOR_DEPTH != 16
#error "LV_COLOR_DEPTH should be 16bit to match SquareLine Studio's settings"
#endif
#if LV_COLOR_16_SWAP != 1
#error "LV_COLOR_16_SWAP should be 1 to match SquareLine Studio's settings"
#endif

#include "led_strip.h"
#ifndef HF_ws2812
#define HF_ws2812 0
#endif
#if HF_ws2812
extern led_strip_handle_t led_strip;
#endif
#define LED_STRIP_LED_NUMBERS 8

// Screen index: 1=home, 2=time, 3=working, 4=wifi-prov
uint8_t HF_ui_screen_id = 1;

void my_timer2(lv_timer_t* timer)
{
    (void)timer;
#if HF_ws2812
    // ws2812 LED animation placeholder
#endif
}

void LVGL_knob_event(void* event)
{
    ESP_LOGI(TAG, "Knob event %d", (int)(uintptr_t)event);

    if ((knob_event_t)(uintptr_t)event == KNOB_LEFT)
    {
        if (HF_ui_screen_id == 1) {
            ui_homescreen_adjust_set_temp(+0.5f);
        } else if (HF_ui_screen_id == 2) {
            selected_index++;
            if (selected_index > options_max_num)
                selected_index = 0;
            lv_roller_set_selected(ui_Roller1, selected_index, LV_ANIM_ON);
        }
    }
    else if ((knob_event_t)(uintptr_t)event == KNOB_RIGHT)
    {
        if (HF_ui_screen_id == 1) {
            ui_homescreen_adjust_set_temp(-0.5f);
        } else if (HF_ui_screen_id == 2) {
            selected_index--;
            if (selected_index < 0)
                selected_index = options_max_num;
            lv_roller_set_selected(ui_Roller1, selected_index, LV_ANIM_ON);
        }
    }
}

void LVGL_button_event(void* event)
{
    static uint8_t last_event = BUTTON_PRESS_DOWN;
    ESP_LOGI(TAG, "Button event %d", (int)(uintptr_t)event);

    if ((button_event_t)(uintptr_t)event == BUTTON_PRESS_DOWN)
    {
        ESP_LOGI(TAG, "BUTTON_PRESS_DOWN");
    }

    if ((button_event_t)(uintptr_t)event == BUTTON_LONG_PRESS_HOLD)
    {
        if (HF_ui_screen_id == 1)
        {
            last_event = BUTTON_LONG_PRESS_HOLD;
            if (!ui_wifi_is_connected())
            {
                HF_ui_screen_id = 4;
                _ui_screen_change(&ui_wifi_prov, LV_SCR_LOAD_ANIM_NONE, 5, 0, &ui_wifi_prov_screen_init);
                ui_wifi_prov_enter();
            }
            return;
        }
    }

    if ((button_event_t)(uintptr_t)event == BUTTON_PRESS_UP)
    {
        ESP_LOGI(TAG, "BUTTON_PRESS_UP");
        if (last_event == BUTTON_LONG_PRESS_HOLD)
        {
            last_event = BUTTON_PRESS_DOWN;
            return;
        }
        last_event = BUTTON_PRESS_DOWN;

        if (HF_ui_screen_id == 1)
        {
            // Short press on home screen: toggle home/away setpoint
            ui_homescreen_toggle_away();
        }
        else if (HF_ui_screen_id == 2)
        {
            selected_index = lv_roller_get_selected(ui_Roller1);
            ESP_LOGE(TAG, "ui_Roller1 ==%d", selected_index);
            _ui_label_set_property(ui_Label1, _UI_LABEL_PROPERTY_TEXT, options[selected_index]);
            HF_ui_screen_id = 1;
            _ui_screen_change(&ui_Screen1, LV_SCR_LOAD_ANIM_FADE_ON, 5, 0, &ui_Screen1_screen_init);
        }
        else if (HF_ui_screen_id == 3)
        {
            HF_ui_screen_id = 1;
            _ui_screen_change(&ui_Screen1, LV_SCR_LOAD_ANIM_FADE_ON, 5, 0, &ui_Screen1_screen_init);
        }
        else if (HF_ui_screen_id == 4)
        {
            ui_wifi_prov_exit();
            HF_ui_screen_id = 1;
            _ui_screen_change(&ui_Screen1, LV_SCR_LOAD_ANIM_FADE_ON, 5, 0, &ui_Screen1_screen_init);
        }
    }
}

void ui_event_Button3(lv_event_t* e)
{
    lv_event_code_t event_code = lv_event_get_code(e);
    if (event_code == LV_EVENT_CLICKED)
    {
        HF_ui_screen_id = 1;
        _ui_screen_change(&ui_Screen1, LV_SCR_LOAD_ANIM_FADE_ON, 5, 0, &ui_Screen1_screen_init);
    }
}

void ui_event_Button1(lv_event_t* e)
{
    lv_event_code_t event_code = lv_event_get_code(e);
    if (event_code == LV_EVENT_CLICKED)
    {
        HF_ui_screen_id = 1;
        _ui_screen_change(&ui_Screen1, LV_SCR_LOAD_ANIM_FADE_ON, 5, 0, &ui_Screen1_screen_init);
    }
}

void ui_event_Button7(lv_event_t* e)
{
    lv_event_code_t event_code = lv_event_get_code(e);
    if (event_code == LV_EVENT_CLICKED)
    {
        selected_index = lv_roller_get_selected(ui_Roller1);
        HF_number      = options2[selected_index];
        ESP_LOGE(TAG, "ui_Roller1 ==%d", selected_index);
        _ui_label_set_property(ui_Label1, _UI_LABEL_PROPERTY_TEXT, options[selected_index]);
        HF_ui_screen_id = 1;
        _ui_screen_change(&ui_Screen1, LV_SCR_LOAD_ANIM_FADE_ON, 5, 0, &ui_Screen1_screen_init);
    }
}

void ui_init(void)
{
    lv_disp_t*  dispp = lv_disp_get_default();
    lv_theme_t* theme = lv_theme_default_init(dispp, lv_palette_main(LV_PALETTE_BLUE),
                                              lv_palette_main(LV_PALETTE_RED), true, LV_FONT_DEFAULT);
    lv_disp_set_theme(dispp, theme);
    ui_Screen1_screen_init();
    ui_working_screen_init();
    ui_time_screen_init();
    ui_wifi_prov_screen_init();
    ui____initial_actions0 = lv_obj_create(NULL);
    lv_disp_load_scr(ui_Screen1);
}
