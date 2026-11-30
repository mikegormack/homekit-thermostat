#include "ui.h"
#include "lvgl.h"
#include "ui_helpers.h"
#include "ui_dim.h"
#include "esp_log.h"

#include "iot_knob.h"
#include "iot_button.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "screens/ui_menu.h"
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

// Screen index: 1=home, 2=time, 3=working, 4=wifi-prov, 5=settings menu
uint8_t HF_ui_screen_id = 1;

void my_timer2(lv_timer_t* timer)
{
    (void)timer;
#if HF_ws2812
    // ws2812 LED animation placeholder
#endif
}

// Knob and button callbacks arrive in the esp_timer task. They are queued and handled by a timer in
// the LVGL task instead: LVGL is not thread-safe, and the esp_timer task must not be held up.
// On a dimmed display, the first turn or press only wakes it.
#define WAKE_TURN_MS 400  // the rest of that turn: the knob is ignored for so long

typedef enum
{
    INPUT_KNOB,
    INPUT_BUTTON
} input_kind_t;

typedef struct
{
    input_kind_t kind;
    uint8_t      event;  // knob_event_t, or BUTTON_PRESS_DOWN followed by BUTTON_PRESS_UP (a press) or
                         // BUTTON_LONG_PRESS_HOLD (a hold)
} input_t;

static QueueHandle_t s_input_queue;

static void post_input(input_kind_t kind, uint8_t event)
{
    input_t in = {kind, event};
    if (s_input_queue)
        xQueueSend(s_input_queue, &in, 0);
}

void LVGL_knob_event(void* event)
{
    uint8_t ev = (uint8_t)(uintptr_t)event;
    if (ev == KNOB_LEFT || ev == KNOB_RIGHT)
        post_input(INPUT_KNOB, ev);
}

void LVGL_button_event(void* event)
{
    static bool s_hold_sent = false;
    uint8_t     ev = (uint8_t)(uintptr_t)event;

    if (ev == BUTTON_PRESS_DOWN)
    {
        s_hold_sent = false;
        post_input(INPUT_BUTTON, ev);  // wakes the display before the button is released
    }
    else if (ev == BUTTON_PRESS_UP && !s_hold_sent)  // the release after a hold is not a press
        post_input(INPUT_BUTTON, ev);
    else if (ev == BUTTON_LONG_PRESS_HOLD && !s_hold_sent)  // repeats while held
    {
        s_hold_sent = true;
        post_input(INPUT_BUTTON, ev);
    }
}

void ui_go_home(void)
{
    HF_ui_screen_id = 1;
    _ui_screen_change(&ui_Screen1, LV_SCR_LOAD_ANIM_FADE_ON, 5, 0, &ui_Screen1_screen_init);
}

void ui_go_menu(bool top)
{
    HF_ui_screen_id = 5;
    _ui_screen_change(&ui_menu, LV_SCR_LOAD_ANIM_FADE_ON, 5, 0, &ui_menu_screen_init);
    ui_menu_enter(top);
}

void ui_go_wifi_setup(void)
{
    HF_ui_screen_id = 4;
    _ui_screen_change(&ui_wifi_prov, LV_SCR_LOAD_ANIM_NONE, 5, 0, &ui_wifi_prov_screen_init);
    ui_wifi_prov_enter();
}

void ui_copy_ascii(char* dst, size_t size, const char* src)
{
    size_t n = 0;
    for (; n + 1 < size && src[n]; n++)
        dst[n] = (src[n] >= 0x20 && src[n] < 0x7F) ? src[n] : '?';
    dst[n] = '\0';
}

static void handle_knob(void* event)
{
    ESP_LOGI(TAG, "Knob event %d", (int)(uintptr_t)event);

    if ((knob_event_t)(uintptr_t)event == KNOB_LEFT)
    {
        if (HF_ui_screen_id == 1) {
            ui_homescreen_request_adjust(+0.5f);
        } else if (HF_ui_screen_id == 5) {
            ui_menu_knob(+1);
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
            ui_homescreen_request_adjust(-0.5f);
        } else if (HF_ui_screen_id == 5) {
            ui_menu_knob(-1);
        } else if (HF_ui_screen_id == 2) {
            selected_index--;
            if (selected_index < 0)
                selected_index = options_max_num;
            lv_roller_set_selected(ui_Roller1, selected_index, LV_ANIM_ON);
        }
    }
}

static void handle_button(void* event)
{
    ESP_LOGI(TAG, "Button event %d", (int)(uintptr_t)event);

    if ((button_event_t)(uintptr_t)event == BUTTON_LONG_PRESS_HOLD)
    {
        if (HF_ui_screen_id == 1)
            ui_go_menu(true);
        else if (HF_ui_screen_id == 4)
            ui_wifi_prov_hold();
        else if (HF_ui_screen_id == 5)
            ui_menu_hold();
        return;
    }

    if ((button_event_t)(uintptr_t)event == BUTTON_PRESS_UP)
    {
        ESP_LOGI(TAG, "BUTTON_PRESS_UP");
        if (HF_ui_screen_id == 1)
        {
            // Short press on home screen: toggle home/away setpoint
            ui_homescreen_request_toggle_away();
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
            ui_wifi_prov_button();
        }
        else if (HF_ui_screen_id == 5)
        {
            ui_menu_press();
        }
    }
}

static void input_timer_cb(lv_timer_t* timer)
{
    static bool     ignore_turn, ignore_press;
    static uint32_t woken_at;
    input_t         in;

    (void)timer;
    while (xQueueReceive(s_input_queue, &in, 0) == pdTRUE)
    {
        bool woken = ui_dim_input();
        if (in.kind == INPUT_KNOB)
        {
            if (woken)
            {
                ignore_turn = true;
                woken_at    = lv_tick_get();
            }
            else if (lv_tick_elaps(woken_at) >= WAKE_TURN_MS)
                ignore_turn = false;
            if (!ignore_turn)
                handle_knob((void*)(uintptr_t)in.event);
        }
        else if (in.event == BUTTON_PRESS_DOWN)
        {
            ignore_press = woken;
        }
        else
        {
            if (!woken && !ignore_press)
                handle_button((void*)(uintptr_t)in.event);
            ignore_press = false;
        }
    }

    if (HF_ui_screen_id == 4)
        ui_dim_keep_awake();  // WiFi setup: the QR code has to be readable for a phone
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
    ui_menu_screen_init();
    ui____initial_actions0 = lv_obj_create(NULL);
    lv_disp_load_scr(ui_Screen1);
    ui_dim_init();

    s_input_queue = xQueueCreate(16, sizeof(input_t));
    if (s_input_queue)
        lv_timer_create(input_timer_cb, 20, NULL);
}
