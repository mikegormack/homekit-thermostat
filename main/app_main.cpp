/*
 * SPDX-FileCopyrightText: 2023-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */

#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_commands.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_panel_ops.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_app_desc.h"

#include "lvgl.h"
#include "lv_demos.h"
#include "iot_knob.h"
#include "iot_button.h"

#include "bme280.h"
#include "floor_sensor.h"
#include "ui/screens/ui_homescreen.h"
#include <app_wifi_handler.h>
#include "ui/screens/ui_wifi_prov.h"
#include "ui/screens/ui_menu.h"
#include "ui/screens/ui_set_bar.h"
#include "ui/ui_dim.h"

#include <thermostat.h>
#include "ControlServer.h"
#include "EventLog.h"
#include "HomeKit.h"
#include "SystemClock.h"
#include "SystemServer.h"
#include "ThermostatControl.h"
#include "TrendLog.h"
#include "FanControl.h"
#include "Timezones.h"
#include "WebBase.h"
#include "WebLog.h"
#include "relay_pins.h"

//************** */
#include "led_strip.h"
#include "esp_log.h"
#include "esp_err.h"

//***************** */

//*************************************************** */

#define  CONFIG_EXAMPLE_LCD_CONTROLLER_SH8601   1
#include "esp_lcd_sh8601.h"
#define   CONFIG_EXAMPLE_LCD_TOUCH_CONTROLLER_CST816S  1
#include "esp_lcd_touch_cst816s.h"

extern "C" {
    void ui_init(void);
    void LVGL_knob_event(void *event);
    void LVGL_button_event(void *event);
}

static const char *TAG = "example";

static SemaphoreHandle_t lvgl_mux = NULL;

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//////////////////// Please update the following configuration according to your LCD spec //////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
#define EXAMPLE_LCD_HOST               (SPI2_HOST)
#define EXAMPLE_LCD_BK_LIGHT_ON_LEVEL  1
#define EXAMPLE_LCD_BK_LIGHT_OFF_LEVEL !EXAMPLE_LCD_BK_LIGHT_ON_LEVEL
#define EXAMPLE_PIN_NUM_LCD_CS            (GPIO_NUM_12)
#define EXAMPLE_PIN_NUM_LCD_PCLK          (GPIO_NUM_10)
#define EXAMPLE_PIN_NUM_LCD_DATA0         (GPIO_NUM_13)
#define EXAMPLE_PIN_NUM_LCD_DATA1         (GPIO_NUM_11)
#define EXAMPLE_PIN_NUM_LCD_DATA2         (GPIO_NUM_14)
#define EXAMPLE_PIN_NUM_LCD_DATA3         (GPIO_NUM_9)
#define EXAMPLE_PIN_NUM_LCD_RST           (GPIO_NUM_8)
#define EXAMPLE_PIN_NUM_BK_LIGHT          (GPIO_NUM_17)

// The pixel number in horizontal and vertical
#if CONFIG_EXAMPLE_LCD_CONTROLLER_SH8601
#define EXAMPLE_LCD_H_RES             471// 466
#define EXAMPLE_LCD_V_RES             466// 466
#endif

#if CONFIG_LV_COLOR_DEPTH == 32
#define LCD_BIT_PER_PIXEL       (24)
#elif CONFIG_LV_COLOR_DEPTH == 16
#define LCD_BIT_PER_PIXEL       (16)
#endif

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//////////////////// Please update the following configuration according to your touch spec ////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
#define  CONFIG_EXAMPLE_LCD_TOUCH_ENABLED  1
#if CONFIG_EXAMPLE_LCD_TOUCH_ENABLED
#define EXAMPLE_TOUCH_HOST                (I2C_NUM_0)

#define EXAMPLE_PIN_NUM_TOUCH_SCL         (GPIO_NUM_3)
#define EXAMPLE_PIN_NUM_TOUCH_SDA         (GPIO_NUM_1)
#define EXAMPLE_PIN_NUM_TOUCH_RST         (GPIO_NUM_2)
#define EXAMPLE_PIN_NUM_TOUCH_INT         (GPIO_NUM_4)

esp_lcd_touch_handle_t tp = NULL;
#endif


typedef enum {
    BSP_BTN_PRESS = GPIO_NUM_0,
} bsp_button_t;

#define BSP_ENCODER_A         (GPIO_NUM_6)
#define BSP_ENCODER_B         (GPIO_NUM_5)

#define SENSOR_I2C_PORT       (I2C_NUM_1)
#define SENSOR_PIN_SDA        (GPIO_NUM_40)
#define SENSOR_PIN_SCL        (GPIO_NUM_39)

// Floor probe. The resistors are R3 and R4 of the board; the probe is wired to it, so its two values
// have to match the one in use (10 kOhm at 25 degC is the most common for floor heating).
#define FLOOR_PROBE_R25       10000.0f
#define FLOOR_PROBE_BETA      3950.0f
#define FLOOR_R_PULLUP        10000.0f
#define FLOOR_R_SERIES        100.0f

static bme280_handle_t       bme280       = NULL;
static floor_sensor_handle_t floor_sensor = NULL;
static esp_lcd_panel_io_handle_t s_lcd_io = NULL;
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
//////////////////// Please update the following configuration according to LVGL ///////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
#define EXAMPLE_LVGL_BUFF_SIZE         (EXAMPLE_LCD_H_RES * 20)
#define EXAMPLE_LVGL_TICK_PERIOD_MS    2
#define EXAMPLE_LVGL_TASK_MAX_DELAY_MS 500
#define EXAMPLE_LVGL_TASK_MIN_DELAY_MS 2
#define EXAMPLE_LVGL_TASK_STACK_SIZE   (6 * 1024)
#define EXAMPLE_LVGL_TASK_PRIORITY     2

#define HF_ws2812  0

#if  HF_ws2812
// GPIO assignment
#define LED_STRIP_BLINK_GPIO  21
// Numbers of the LED in the strip
#define LED_STRIP_LED_NUMBERS 8
// 10MHz resolution, 1 tick = 0.1us (led strip needs a high resolution)
#define LED_STRIP_RMT_RES_HZ  (10 * 1000 * 1000)
  led_strip_handle_t led_strip=NULL;
led_strip_handle_t configure_led(void)
{
    // LED strip general initialization, according to your led board design
    led_strip_config_t strip_config = {
        .strip_gpio_num = LED_STRIP_BLINK_GPIO,
        .max_leds = LED_STRIP_LED_NUMBERS,
        .led_pixel_format = LED_PIXEL_FORMAT_GRB,
        .led_model = LED_MODEL_WS2812,
        .flags = {},
    };

    // LED strip backend configuration: RMT
    led_strip_rmt_config_t rmt_config = {
#if ESP_IDF_VERSION < ESP_IDF_VERSION_VAL(5, 0, 0)
        .rmt_channel = 0,
#else
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = LED_STRIP_RMT_RES_HZ,
        .flags = {},
#endif
    };

    // LED Strip object handle
    led_strip_handle_t led_strip;
    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_config, &rmt_config, &led_strip));
    ESP_LOGI(TAG, "Created LED strip object with RMT backend");
    return led_strip;
}
#endif

static bool example_notify_lvgl_flush_ready(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_io_event_data_t *edata, void *user_ctx)
{
    lv_disp_drv_t *disp_driver = (lv_disp_drv_t *)user_ctx;
    lv_disp_flush_ready(disp_driver);
    return false;
}

static void example_lvgl_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_map)
{
    esp_lcd_panel_handle_t panel_handle = (esp_lcd_panel_handle_t) drv->user_data;
    const int offsetx1 = area->x1;
    const int offsetx2 = area->x2;
    const int offsety1 = area->y1;
    const int offsety2 = area->y2;

#if LCD_BIT_PER_PIXEL == 24
    uint8_t *to = (uint8_t *)color_map;
    uint8_t temp = 0;
    uint16_t pixel_num = (offsetx2 - offsetx1 + 1) * (offsety2 - offsety1 + 1);

    // Special dealing for first pixel
    temp = color_map[0].ch.blue;
    *to++ = color_map[0].ch.red;
    *to++ = color_map[0].ch.green;
    *to++ = temp;
    // Normal dealing for other pixels
    for (int i = 1; i < pixel_num; i++) {
        *to++ = color_map[i].ch.red;
        *to++ = color_map[i].ch.green;
        *to++ = color_map[i].ch.blue;
    }
#endif

    // copy a buffer's content to a specific area of the display
    esp_lcd_panel_draw_bitmap(panel_handle, offsetx1, offsety1, offsetx2 + 1, offsety2 + 1, color_map);
}

/* Rotate display and touch, when rotated screen in LVGL. Called when driver parameters are updated. */
static void example_lvgl_update_cb(lv_disp_drv_t *drv)
{
    esp_lcd_panel_handle_t panel_handle = (esp_lcd_panel_handle_t) drv->user_data;

    switch (drv->rotated) {
    case LV_DISP_ROT_NONE:
        esp_lcd_panel_swap_xy(panel_handle, false);
        esp_lcd_panel_mirror(panel_handle, true, false);
        break;
    case LV_DISP_ROT_90:
        esp_lcd_panel_swap_xy(panel_handle, true);
        esp_lcd_panel_mirror(panel_handle, true, true);
        break;
    case LV_DISP_ROT_180:
        esp_lcd_panel_swap_xy(panel_handle, false);
        esp_lcd_panel_mirror(panel_handle, false, true);
        break;
    case LV_DISP_ROT_270:
        esp_lcd_panel_swap_xy(panel_handle, true);
        esp_lcd_panel_mirror(panel_handle, false, false);
        break;
    }
}

void example_lvgl_rounder_cb(struct _lv_disp_drv_t *disp_drv, lv_area_t *area)
{
    uint16_t x1 = area->x1;
    uint16_t x2 = area->x2;

#if CONFIG_EXAMPLE_LCD_CONTROLLER_GC9B71 || CONFIG_EXAMPLE_LCD_CONTROLLER_SH8601
    uint16_t y1 = area->y1;
    uint16_t y2 = area->y2;

    // round the start of coordinate down to the nearest 2M number
    area->x1 = (x1 >> 1) << 1;
    area->y1 = (y1 >> 1) << 1;
    // round the end of coordinate up to the nearest 2N+1 number
    area->x2 = ((x2 >> 1) << 1) + 1;
    area->y2 = ((y2 >> 1) << 1) + 1;
#endif
}

#if CONFIG_EXAMPLE_LCD_TOUCH_ENABLED
static SemaphoreHandle_t touch_mux = NULL;

static void example_lvgl_touch_cb(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
    esp_lcd_touch_handle_t tp = (esp_lcd_touch_handle_t)drv->user_data;
    assert(tp);

    esp_lcd_touch_point_data_t touch_data[1] = {};
    uint8_t tp_cnt = 0;
#if EXAMPLE_PIN_NUM_TOUCH_INT >= 0
    if (xSemaphoreTake(touch_mux, 0) == pdTRUE) {
        esp_lcd_touch_read_data(tp);
    }
#else
    esp_lcd_touch_read_data(tp);
#endif

    esp_lcd_touch_get_data(tp, touch_data, &tp_cnt, 1);
    if (tp_cnt > 0) {
        data->point.x = touch_data[0].x;
        data->point.y = touch_data[0].y;
        data->state = LV_INDEV_STATE_PRESSED;
        ESP_LOGD(TAG, "Touch position: %d,%d", touch_data[0].x, touch_data[0].y);
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

static void example_touch_isr_cb(esp_lcd_touch_handle_t tp)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    xSemaphoreGiveFromISR(touch_mux, &xHigherPriorityTaskWoken);

    if (xHigherPriorityTaskWoken) {
        portYIELD_FROM_ISR();
    }
}
#endif

static void example_increase_lvgl_tick(void *arg)
{
    lv_tick_inc(EXAMPLE_LVGL_TICK_PERIOD_MS);
}

static bool example_lvgl_lock(int timeout_ms)
{
    assert(lvgl_mux && "bsp_display_start must be called first");

    const TickType_t timeout_ticks = (timeout_ms == -1) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return xSemaphoreTake(lvgl_mux, timeout_ticks) == pdTRUE;
}

static void example_lvgl_unlock(void)
{
    assert(lvgl_mux && "bsp_display_start must be called first");
    xSemaphoreGive(lvgl_mux);
}

static void example_lvgl_port_task(void *arg)
{
    ESP_LOGI(TAG, "Starting LVGL task");
    uint32_t task_delay_ms = EXAMPLE_LVGL_TASK_MAX_DELAY_MS;
    while (1) {
        if (example_lvgl_lock(-1)) {
            task_delay_ms = lv_timer_handler();
            example_lvgl_unlock();
        }
        if (task_delay_ms > EXAMPLE_LVGL_TASK_MAX_DELAY_MS) {
            task_delay_ms = EXAMPLE_LVGL_TASK_MAX_DELAY_MS;
        } else if (task_delay_ms < EXAMPLE_LVGL_TASK_MIN_DELAY_MS) {
            task_delay_ms = EXAMPLE_LVGL_TASK_MIN_DELAY_MS;
        }
        vTaskDelay(pdMS_TO_TICKS(task_delay_ms));
    }
}

#if CONFIG_EXAMPLE_LCD_CONTROLLER_SH8601
#define  R151ASM  0
static const sh8601_lcd_init_cmd_t lcd_init_cmds[] = {
//1.32 inch AMOLED from DWO LIMITED
// Part number: DO0132FMST01-QSPI
// Size: 1.5 inch
// Resolution: 466x466
// Signal interface:  QSPI
    #if  R151ASM
    {0xFE, (uint8_t []){0x00}, 0, 0},
    {0xC4, (uint8_t []){0x80}, 1, 0},
    {0x3A, (uint8_t []){0x55}, 1, 0},
    {0x35, (uint8_t []){0x00}, 0, 10},
    {0x53, (uint8_t []){0x20}, 1, 10},
    {LCD_CMD_WRDISBV, (uint8_t []){0xFF}, 1, 10},
    {0x63, (uint8_t []){0xFF}, 1, 10},
    {0x2A, (uint8_t []){0x00,0x06,0x01,0xD7}, 4, 0},
    {0x2B, (uint8_t []){0x00,0x00,0x01,0xD1}, 4, 0},

    {0x11, (uint8_t []){0x00}, 0, 60},
    {0x29, (uint8_t []){0x00}, 0, 0},

    #else
    //HF
    {0xFE, (uint8_t []){0x00}, 0, 0},
    {0xC4, (uint8_t []){0x80}, 1, 0},
    {0x3A, (uint8_t []){0x55}, 1, 0},
    {0x35, (uint8_t []){0x00}, 0, 10},
    {0x53, (uint8_t []){0x20}, 1, 10},
    {LCD_CMD_WRDISBV, (uint8_t []){0xFF}, 1, 10},
    {0x63, (uint8_t []){0xFF}, 1, 10},
    {0x2A, (uint8_t []){0x00,0x06,0x01,0xDD}, 4, 0},
    {0x2B, (uint8_t []){0x00,0x00,0x01,0xD1}, 4, 0},
    {0x11, (uint8_t []){0x00}, 0, 60},
    {0x29, (uint8_t []){0x00}, 0, 0},
    #endif
};
#endif


//***************The following code is for standardizing the event triggering of rotary encoders and buttons.**************** */

static knob_handle_t knob = NULL;

const char *knob_event_table[] = {
    "KNOB_LEFT",
    "KNOB_RIGHT",
    "KNOB_H_LIM",
    "KNOB_L_LIM",
    "KNOB_ZERO",
};

static void knob_event_cb(void *arg, void *data)
{
    ESP_LOGI(TAG, "knob event %s, %d", knob_event_table[(knob_event_t)(uintptr_t)data], iot_knob_get_count_value(knob));
    LVGL_knob_event(data);
}

void knob_init(uint8_t encoder_a, uint8_t encoder_b)
{
    knob_config_t cfg = {
        .default_direction = 0,
        .gpio_encoder_a = encoder_a,
        .gpio_encoder_b = encoder_b,
        .enable_power_save =
#if CONFIG_PM_ENABLE
            true,
#else
            false,
#endif
    };

    knob = iot_knob_create(&cfg);
    assert(knob);
    esp_err_t err = iot_knob_register_cb(knob, KNOB_LEFT, knob_event_cb, (void *)KNOB_LEFT);
    err |= iot_knob_register_cb(knob, KNOB_RIGHT, knob_event_cb, (void *)KNOB_RIGHT);
    err |= iot_knob_register_cb(knob, KNOB_H_LIM, knob_event_cb, (void *)KNOB_H_LIM);
    err |= iot_knob_register_cb(knob, KNOB_L_LIM, knob_event_cb, (void *)KNOB_L_LIM);
    err |= iot_knob_register_cb(knob, KNOB_ZERO, knob_event_cb, (void *)KNOB_ZERO);
    ESP_ERROR_CHECK(err);
}

//*********按键**** */
#if CONFIG_IDF_TARGET_ESP32C3 || CONFIG_IDF_TARGET_ESP32C2 || CONFIG_IDF_TARGET_ESP32H2 || CONFIG_IDF_TARGET_ESP32C6
#define BOOT_BUTTON_NUM         9
#else
#define BOOT_BUTTON_NUM         0
#endif
#define BUTTON_ACTIVE_LEVEL     0
const char *button_event_table[] = {
    "BUTTON_PRESS_DOWN",
    "BUTTON_PRESS_UP",
    "BUTTON_PRESS_REPEAT",
    "BUTTON_PRESS_REPEAT_DONE",
    "BUTTON_SINGLE_CLICK",
    "BUTTON_DOUBLE_CLICK",
    "BUTTON_MULTIPLE_CLICK",
    "BUTTON_LONG_PRESS_START",
    "BUTTON_LONG_PRESS_HOLD",
    "BUTTON_LONG_PRESS_UP",
    "BUTTON_PRESS_END",
};

static void button_event_cb(void *arg, void *data)
{
    ESP_LOGI(TAG, "Button event %s", button_event_table[(button_event_t)(uintptr_t)data]);
    LVGL_button_event(data);
}

void button_init(uint32_t button_num)
{
    button_config_t btn_cfg = {
        .type = BUTTON_TYPE_GPIO,
        .long_press_time = 0,
        .short_press_time = 0,
        .gpio_button_config = {
            .gpio_num = static_cast<int32_t>(button_num),
            .active_level = BUTTON_ACTIVE_LEVEL,
#if CONFIG_GPIO_BUTTON_SUPPORT_POWER_SAVE
            .enable_power_save = true,
#endif
        },
    };
    button_handle_t btn = iot_button_create(&btn_cfg);
    assert(btn);
    esp_err_t err = iot_button_register_cb(btn, BUTTON_PRESS_DOWN, button_event_cb, (void *)BUTTON_PRESS_DOWN);
    err |= iot_button_register_cb(btn, BUTTON_PRESS_UP, button_event_cb, (void *)BUTTON_PRESS_UP);
    err |= iot_button_register_cb(btn, BUTTON_PRESS_REPEAT, button_event_cb, (void *)BUTTON_PRESS_REPEAT);
    err |= iot_button_register_cb(btn, BUTTON_PRESS_REPEAT_DONE, button_event_cb, (void *)BUTTON_PRESS_REPEAT_DONE);
    err |= iot_button_register_cb(btn, BUTTON_SINGLE_CLICK, button_event_cb, (void *)BUTTON_SINGLE_CLICK);
    err |= iot_button_register_cb(btn, BUTTON_DOUBLE_CLICK, button_event_cb, (void *)BUTTON_DOUBLE_CLICK);
    err |= iot_button_register_cb(btn, BUTTON_LONG_PRESS_START, button_event_cb, (void *)BUTTON_LONG_PRESS_START);
    err |= iot_button_register_cb(btn, BUTTON_LONG_PRESS_HOLD, button_event_cb, (void *)BUTTON_LONG_PRESS_HOLD);
    err |= iot_button_register_cb(btn, BUTTON_LONG_PRESS_UP, button_event_cb, (void *)BUTTON_LONG_PRESS_UP);
    err |= iot_button_register_cb(btn, BUTTON_PRESS_END, button_event_cb, (void *)BUTTON_PRESS_END);

#if CONFIG_ENTER_LIGHT_SLEEP_MODE_MANUALLY
    button_power_save_config_t config = {
        .enter_power_save_cb = button_enter_power_save,
    };
    err |= iot_button_register_power_save_cb(&config);
#endif

    ESP_ERROR_CHECK(err);
}

// Over QSPI the display takes a 32 bit word: how to send it (opcode), the command and a zero byte. It ignores
// a command without the rest. The SH8601 driver has the same opcode, but only for itself.
#define LCD_QSPI_OPCODE_WRITE_CMD  0x02
#define LCD_QSPI_CMD(cmd)          ((LCD_QSPI_OPCODE_WRITE_CMD << 24) | ((cmd) << 8))

// Called in the LVGL task, which also draws: two tasks must not use the display at the same time.
static void set_backlight_brightness(int percent)
{
    if (!s_lcd_io) return;
    uint8_t val = (uint8_t)((percent * 0xFF) / 100);
    esp_lcd_panel_io_tx_param(s_lcd_io, LCD_QSPI_CMD(LCD_CMD_WRDISBV), &val, 1);
}

static EventLog          s_event_log;
static Thermostat        s_thermostat;
static ThermostatControl s_control(s_thermostat, s_event_log);
static FanControl        s_fan(s_event_log);
static HomeKit           s_homekit(s_control);
static TrendLog          s_trend;
static SystemClock       s_clock;
static WebBase           s_web;
static SystemServer      s_system_server;
static ControlServer     s_control_server;

// Called from the control task whenever the state has been evaluated.
static void update_homescreen(const ThermostatControl::Status &st)
{
    wifi_info_t wifi;
    wifi_handler_update_rssi();  // may block, so not with the LVGL lock held
    wifi_handler_get_info(&wifi);

    ui_homescreen_status_t home = {};
    home.primary_floor        = st.primary == ThermostatControl::Sensor::FLOOR;
    home.sensor_ok            = st.main().ok;
    home.temperature          = st.main().temperature;
    home.alt_ok               = st.other().ok;
    home.alt_temperature      = st.other().temperature;
    home.humidity_ok          = st.ambient().ok;
    home.humidity             = st.humidity;
    home.setpoint             = st.th.setpoint;
    home.heating              = st.th.heating;
    home.away                 = st.th.away;
    home.override_active      = st.th.override_active;
    home.override_remaining_s = st.th.override_remaining_s;
    home.time_valid           = st.th.time_valid;
    home.schedule             = st.th.mode == Thermostat::Mode::SCHEDULE;
    home.off                  = st.th.off;
    home.frost                = st.th.frost;
    home.fan                  = st.fan.running;
    home.wifi_rssi            = wifi.connected ? wifi.rssi : 0;

    if (!example_lvgl_lock(500))
        return;
    ui_homescreen_update(&home);
    example_lvgl_unlock();
}

static void log_boot(void)
{
    esp_reset_reason_t rr    = esp_reset_reason();
    bool               crash = rr == ESP_RST_PANIC || rr == ESP_RST_INT_WDT || rr == ESP_RST_TASK_WDT || rr == ESP_RST_WDT;
    s_event_log.add(LogSrc::SYSTEM, crash ? LogEvt::CRASH : LogEvt::BOOT, (uint16_t)rr);
}

static void fan_relay(bool on);

static void thermostat_start(void)
{
    s_thermostat.set_heating_callback([](bool on) {
        // TODO: no heating output is defined for this hardware yet. Switch the relay/boiler here.
        ESP_LOGI(TAG, "Heat demand %s", on ? "on" : "off");
    });
    s_fan.set_output(fan_relay);
    s_control.set_fan(&s_fan);

    s_control.on_update = [](const ThermostatControl::Status &st) {
        update_homescreen(st);
        s_clock.update();
        s_homekit.update(st);
        s_trend.update(st);
    };
    s_control.start(bme280, floor_sensor);
}

#if CONFIG_ESP_CONSOLE_UART
#error "RELAY1 is on the pin UART0 sends on. Set the console to USB Serial/JTAG (Component config > ESP System Settings)."
#endif

// Both relays off, latched: the pins then stay low through a restart or crash, while the chip's boot code
// would otherwise send text on RELAY1. Whatever drives the relays later has to call gpio_hold_dis() first.
static void relays_off(void)
{
    const gpio_num_t pins[] = {(gpio_num_t)RELAY1_GPIO, (gpio_num_t)RELAY2_GPIO};
    for (gpio_num_t pin : pins) {
        ESP_ERROR_CHECK(gpio_set_level(pin, 0));
        const gpio_config_t cfg = {
            .pin_bit_mask = 1ULL << pin,
            .mode         = GPIO_MODE_OUTPUT,
            .pull_up_en   = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_ENABLE,
            .intr_type    = GPIO_INTR_DISABLE,
        };
        ESP_ERROR_CHECK(gpio_config(&cfg));
        ESP_ERROR_CHECK(gpio_hold_en(pin));
    }
}

// The fan, from the control task. Held only while off, so that a restart cannot leave it latched on (see
// relays_off()).
static void fan_relay(bool on)
{
    const gpio_num_t pin = (gpio_num_t)RELAY2_GPIO;
    if (on)
    {
        gpio_hold_dis(pin);
        gpio_set_level(pin, 1);
    }
    else
    {
        gpio_set_level(pin, 0);
        gpio_hold_en(pin);
    }
}

static const char *restart_text(void)
{
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON:  return "power on";
        case ESP_RST_SW:       return "software";
        case ESP_RST_BROWNOUT: return "low voltage";
        case ESP_RST_PANIC:
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:      return "crash";
        default:               return "other";
    }
}

// The menu calls these in the LVGL task: nothing here may block or touch NVS.
static void menu_init(void)
{
    static_assert(UI_MENU_WINDOWS == Thermostat::MAX_WINDOWS);
    static_assert(UI_SENSORS == ThermostatControl::NUM_SENSORS);
    static_assert(UI_SENSOR_AMBIENT == (int)ThermostatControl::Sensor::AMBIENT);
    static_assert(UI_SENSOR_FLOOR == (int)ThermostatControl::Sensor::FLOOR);
    static_assert(UI_MENU_MIN_SETPOINT == Thermostat::MIN_SETPOINT && UI_MENU_MAX_SETPOINT == Thermostat::MAX_SETPOINT);

    static_assert(UI_SET_BAR_MIN == Thermostat::MIN_SETPOINT && UI_SET_BAR_MAX == Thermostat::MAX_SETPOINT);
    static_assert(UI_MODES == Thermostat::NUM_MODES);
    static_assert(UI_MODE_SCHEDULE == (int)Thermostat::Mode::SCHEDULE && UI_MODE_AWAY == (int)Thermostat::Mode::AWAY &&
                  UI_MODE_OFF == (int)Thermostat::Mode::OFF);
    static_assert(UI_MENU_AWAY_SETPOINT == Thermostat::AWAY_SETPOINT);
    static_assert(UI_FAN_MODES == FanControl::NUM_MODES && UI_FAN_OFF == (int)FanControl::Mode::OFF &&
                  UI_FAN_ON == (int)FanControl::Mode::ON && UI_FAN_AUTO == (int)FanControl::Mode::AUTO);
    static_assert(UI_MENU_FROST_SETPOINT == Thermostat::FROST_SETPOINT);

    static const ui_menu_callbacks_t menu_cbs = {
        .get_status =
            [](ui_menu_status_t *out) {
                Thermostat::Status st     = s_control.status().th;
                out->override_active      = st.override_active;
                out->override_remaining_s = st.override_remaining_s;
                out->setpoint             = st.setpoint;
                out->away                 = st.away;
                out->mode                 = (ui_mode_t)st.mode;
                out->frost                = st.frost;
                FanControl::Status fan    = s_fan.status();
                out->fan_mode             = (ui_fan_mode_t)fan.mode;
                out->fan_running          = fan.running;
                out->fan_remaining_s      = fan.remaining_s;
                out->fan_limit            = fan.limit;
                out->fan_minutes          = fan.minutes;
            },
        .start_manual =
            [](float setpoint, int minutes) { s_control.request_override(LogSrc::KNOB, setpoint, minutes / 60.0f); },
        .stop_manual = []() { s_control.request_clear(LogSrc::KNOB); },
        .set_mode    = [](int mode) { s_control.request_mode(LogSrc::KNOB, (Thermostat::Mode)mode); },
        .set_frost   = [](bool on) { s_control.request_frost(LogSrc::KNOB, on); },
        .get_window =
            [](int day, int idx, ui_menu_window_t *out) {
                Thermostat::TimeWindow w = s_thermostat.get_window((Thermostat::DayType)day, idx);
                out->enabled             = w.enabled;
                out->start_h             = w.start_h;
                out->start_min           = w.start_min;
                out->end_h               = w.end_h;
                out->end_min             = w.end_min;
                out->setpoint            = w.setpoint;
            },
        .save_window =
            [](int day, int idx, const ui_menu_window_t *in) {
                Thermostat::TimeWindow w = {};
                w.enabled                = in->enabled;
                w.start_h                = in->start_h;
                w.start_min              = in->start_min;
                w.end_h                  = in->end_h;
                w.end_min                = in->end_min;
                w.setpoint               = in->setpoint;
                s_control.request_window(LogSrc::KNOB, day, idx, w);
            },
        .timezone_count = timezone_count,
        .timezone_name  = timezone_name,
        .get_timezone   = timezone_current,
        .set_timezone   = [](int idx) { s_control.request_timezone(LogSrc::KNOB, idx); },
        .get_sensor     = []() { return (int)s_control.primary(); },
        .set_sensor = [](int idx) { s_control.request_primary(LogSrc::KNOB, (ThermostatControl::Sensor)idx); },
        .get_reading =
            [](int idx, float *temperature) {
                ThermostatControl::Reading r = s_control.status().reading[idx];
                *temperature                 = r.temperature;
                return r.ok;
            },
        .save_state =
            []() {
                switch (s_control.save_state()) {
                    case ThermostatControl::SaveState::PENDING: return UI_SAVE_PENDING;
                    case ThermostatControl::SaveState::OK:      return UI_SAVE_OK;
                    default:                                    return UI_SAVE_FAILED;
                }
            },
        .get_wifi       = wifi_handler_get_info,
        .get_homekit    = [](homekit_status_t *out) { s_homekit.status(out); },
        .open_pairing   = []() { s_homekit.open_pairing(); },
        .remove_pairing = []() { s_homekit.remove_pairing(); },
        .get_info =
            [](ui_menu_info_t *out) {
                const esp_app_desc_t *desc = esp_app_get_description();
                snprintf(out->version, sizeof(out->version), "%s", desc->version);
                snprintf(out->built, sizeof(out->built), "%s %.5s", desc->date, desc->time);
                out->restart   = restart_text();
                out->uptime_s  = (uint32_t)(esp_timer_get_time() / 1000000);
                out->heap_free = esp_get_free_heap_size();
            },
        .set_fan = [](int mode) { s_control.request_fan_mode(LogSrc::KNOB, (FanControl::Mode)mode); },
    };
    ui_menu_register_callbacks(&menu_cbs);
}

static void web_start(void)
{
    s_control_server.status         = []() { return s_control.status(); };
    s_control_server.time_from_rtc  = []() { return s_clock.source() == SystemClock::Source::RTC; };
    s_system_server.rtc             = []() -> const char * {
        switch (s_clock.rtc()) {
            case SystemClock::Rtc::OK:   return s_clock.backup() ? "running" : "running, but without backup supply";
            case SystemClock::Rtc::LOST: return "no time, waiting for NTP";
            default:                     return "not found";
        }
    };
    s_control_server.override_set   = [](float sp, float hours) { s_control.request_override(LogSrc::WEB, sp, hours); };
    s_control_server.override_clear = []() { s_control.request_clear(LogSrc::WEB); };
    s_control_server.sched_get      = [](int day, int idx) {
        return s_thermostat.get_window((Thermostat::DayType)day, idx);
    };
    s_control_server.sched_set = [](const ControlServer::Week &week) {
        for (int d = 0; d < ControlServer::NUM_DAYS; d++)
            for (int i = 0; i < ControlServer::NUM_WINDOWS; i++)
                s_thermostat.set_window((Thermostat::DayType)d, i, week[d][i]);
        bool saved = s_thermostat.save() == ESP_OK;
        s_event_log.add(LogSrc::WEB, LogEvt::SCHED_SAVED);
        s_control.request_refresh();
        return saved;
    };
    s_control_server.tz_get = []() { return timezone_load(); };
    s_control_server.tz_set = [](int idx) {
        timezone_apply(idx);
        s_event_log.add(LogSrc::WEB, LogEvt::TIMEZONE, (uint16_t)idx);
        s_control.request_refresh();
    };
    s_control_server.sensor_set = [](int idx) {
        bool saved = s_control.set_primary(LogSrc::WEB, (ThermostatControl::Sensor)idx);
        s_control.request_refresh();
        return saved;
    };
    s_control_server.mode_set = [](Thermostat::Mode mode) {
        bool saved = s_control.set_mode(LogSrc::WEB, mode);
        s_control.request_refresh();
        return saved;
    };
    s_control_server.frost_set = [](bool on) {
        bool saved = s_control.set_frost(LogSrc::WEB, on);
        s_control.request_refresh();
        return saved;
    };
    s_control_server.fan_set = [](int mode, int limit, int minutes) {
        bool saved = true;
        if (limit)
            saved = s_fan.set_settings(LogSrc::WEB, limit, minutes);
        if (mode >= 0)
            saved = s_fan.set_mode(LogSrc::WEB, (FanControl::Mode)mode) && saved;
        s_control.request_refresh();
        return saved;
    };
    s_control_server.log_get   = [](char *buf, int len) { return s_event_log.toJson(buf, len); };
    s_control_server.log_clear = []() { s_event_log.clear(); };
    s_control_server.trend_get   = [](int hours, size_t *len) { return s_trend.json(hours, len); };
    s_control_server.trend_csv   = [](int hours, const std::function<bool(const char *, size_t)> &send) {
        return s_trend.csv(hours, send);
    };
    s_control_server.trend_clear = []() { s_trend.clear(); };

    s_web.start();
    if (!s_web.getHandle())
        return;
    s_system_server.start(s_web.getHandle());
    s_control_server.start(s_web.getHandle());
}

extern "C" void app_main(void)
{
    relays_off();
    weblog::init();  // before other tasks start, so their output is captured

    static lv_disp_draw_buf_t disp_buf;
    static lv_disp_drv_t disp_drv;

    ESP_LOGI(TAG, "Enable display power");
    gpio_config_t bk_gpio_config = {
        .pin_bit_mask = 1ULL << EXAMPLE_PIN_NUM_BK_LIGHT,
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&bk_gpio_config));
    gpio_set_level(EXAMPLE_PIN_NUM_BK_LIGHT, 1);

    ESP_LOGI(TAG, "Initialize SPI bus");
#if CONFIG_EXAMPLE_LCD_CONTROLLER_SH8601
    const spi_bus_config_t buscfg = {
        .data0_io_num = EXAMPLE_PIN_NUM_LCD_DATA0,
        .data1_io_num = EXAMPLE_PIN_NUM_LCD_DATA1,
        .sclk_io_num = EXAMPLE_PIN_NUM_LCD_PCLK,
        .data2_io_num = EXAMPLE_PIN_NUM_LCD_DATA2,
        .data3_io_num = EXAMPLE_PIN_NUM_LCD_DATA3,
        .data4_io_num = -1,
        .data5_io_num = -1,
        .data6_io_num = -1,
        .data7_io_num = -1,
        .data_io_default_level = false,
        .max_transfer_sz = EXAMPLE_LCD_H_RES * EXAMPLE_LCD_V_RES * LCD_BIT_PER_PIXEL / 8,
        .flags = 0,
        .isr_cpu_id = ESP_INTR_CPU_AFFINITY_AUTO,
        .intr_flags = 0,
    };
#endif
    ESP_ERROR_CHECK(spi_bus_initialize(EXAMPLE_LCD_HOST, &buscfg, SPI_DMA_CH_AUTO));

    ESP_LOGI(TAG, "Install panel IO");
    esp_lcd_panel_io_handle_t io_handle = NULL;
#if CONFIG_EXAMPLE_LCD_CONTROLLER_SH8601
    const esp_lcd_panel_io_spi_config_t io_config = {
        .cs_gpio_num = EXAMPLE_PIN_NUM_LCD_CS,
        .dc_gpio_num = -1,
        .spi_mode = 0,
        .pclk_hz = 40 * 1000 * 1000,
        .trans_queue_depth = 10,
        .on_color_trans_done = example_notify_lvgl_flush_ready,
        .user_ctx = &disp_drv,
        .lcd_cmd_bits = 32,
        .lcd_param_bits = 8,
        .cs_ena_pretrans = 0,
        .cs_ena_posttrans = 0,
        .flags = {
            .dc_high_on_cmd = 0,
            .dc_low_on_data = 0,
            .dc_low_on_param = 0,
            .octal_mode = 0,
            .quad_mode = 1,
            .sio_mode = 0,
            .lsb_first = 0,
            .cs_high_active = 0,
        },
    };
    sh8601_vendor_config_t vendor_config = {
        .init_cmds = lcd_init_cmds,
        .init_cmds_size = sizeof(lcd_init_cmds) / sizeof(sh8601_lcd_init_cmd_t),
        .flags = {
            .use_qspi_interface = 1,
        },
    };
#endif
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)EXAMPLE_LCD_HOST, &io_config, &io_handle));
    s_lcd_io = io_handle;

    esp_lcd_panel_handle_t panel_handle = NULL;
    const esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = EXAMPLE_PIN_NUM_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .data_endian = LCD_RGB_DATA_ENDIAN_BIG,
        .bits_per_pixel = LCD_BIT_PER_PIXEL,
        .flags = {},
        .vendor_config = &vendor_config,
    };
    ESP_LOGI(TAG, "Install LCD driver");
#if CONFIG_EXAMPLE_LCD_CONTROLLER_SH8601
    ESP_ERROR_CHECK(esp_lcd_new_panel_sh8601(io_handle, &panel_config, &panel_handle));
#endif

    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_handle, true));

#if CONFIG_EXAMPLE_LCD_TOUCH_ENABLED
    ESP_LOGI(TAG, "Initialize I2C bus");
    i2c_master_bus_config_t i2c_bus_conf = {
        .i2c_port = EXAMPLE_TOUCH_HOST,
        .sda_io_num = EXAMPLE_PIN_NUM_TOUCH_SDA,
        .scl_io_num = EXAMPLE_PIN_NUM_TOUCH_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .intr_priority = 0,
        .trans_queue_depth = 0,
        .flags = {
            .enable_internal_pullup = true,
            .allow_pd = false,
        },
    };
    i2c_master_bus_handle_t i2c_bus = NULL;
    ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_bus_conf, &i2c_bus));

    esp_lcd_panel_io_handle_t tp_io_handle = NULL;
#if CONFIG_EXAMPLE_LCD_TOUCH_CONTROLLER_CST816S
    const esp_lcd_panel_io_i2c_config_t tp_io_config = {
        .dev_addr = ESP_LCD_TOUCH_IO_I2C_CST816S_ADDRESS,
        .on_color_trans_done = nullptr,
        .user_ctx = nullptr,
        .control_phase_bytes = 1,
        .dc_bit_offset = 0,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 0,
        .flags = {
            .dc_low_on_data = 0,
            .disable_control_phase = 1,
        },
        .scl_speed_hz = 400 * 1000,
    };
#endif
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c_v2(i2c_bus, &tp_io_config, &tp_io_handle));

    touch_mux = xSemaphoreCreateBinary();
    assert(touch_mux);

    const esp_lcd_touch_config_t tp_cfg = {
        .x_max = EXAMPLE_LCD_H_RES,
        .y_max = EXAMPLE_LCD_V_RES,
        .rst_gpio_num = EXAMPLE_PIN_NUM_TOUCH_RST,
        .int_gpio_num = EXAMPLE_PIN_NUM_TOUCH_INT,
        .levels = {
            .reset = 0,
            .interrupt = 0,
        },
        .flags = {
            .swap_xy = 0,
            .mirror_x = 0,
            .mirror_y = 0,
        },
        .process_coordinates = nullptr,
        .interrupt_callback = example_touch_isr_cb,
        .user_data = nullptr,
        .driver_data = nullptr,
    };

    ESP_LOGI(TAG, "Initialize touch controller");
#if CONFIG_EXAMPLE_LCD_TOUCH_CONTROLLER_CST816S
    ESP_ERROR_CHECK(esp_lcd_touch_new_i2c_cst816s(tp_io_handle, &tp_cfg, &tp));
#endif
#endif // CONFIG_EXAMPLE_LCD_TOUCH_ENABLED

    ESP_LOGI(TAG, "Initialize sensor I2C bus");
    i2c_master_bus_config_t sensor_bus_conf = {
        .i2c_port          = SENSOR_I2C_PORT,
        .sda_io_num        = SENSOR_PIN_SDA,
        .scl_io_num        = SENSOR_PIN_SCL,
        .clk_source        = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .intr_priority     = 0,
        .trans_queue_depth = 0,
        .flags = {
            .enable_internal_pullup = true,
            .allow_pd = false,
        },
    };
    i2c_master_bus_handle_t sensor_bus = NULL;
    ESP_ERROR_CHECK(i2c_new_master_bus(&sensor_bus_conf, &sensor_bus));

    // First of all: the schedule and the event log need the time
    ESP_LOGI(TAG, "Initialize real-time clock");
    rv3028_handle_t rtc        = NULL;
    bool            rtc_backup = false;
    if (rv3028_init(sensor_bus, &rtc, &rtc_backup) != ESP_OK) {
        ESP_LOGW(TAG, "No real-time clock found");
    }
    s_clock.begin(rtc, rtc_backup);
    wifi_handler_on_time_sync([]() { s_clock.on_ntp_sync(); });

    ESP_LOGI(TAG, "Initialize BME280");
    const bme280_config_t bme280_cfg = {
        .bus      = sensor_bus,
        .dev_addr = BME280_I2C_ADDR_DEFAULT,
    };
    if (bme280_init(&bme280_cfg, &bme280) != ESP_OK) {
        ESP_LOGE(TAG, "Initialize BME280 failed");
    }

    ESP_LOGI(TAG, "Initialize floor sensor");
    const floor_sensor_config_t floor_cfg = {
        .bus      = sensor_bus,
        .r25      = FLOOR_PROBE_R25,
        .beta     = FLOOR_PROBE_BETA,
        .r_pullup = FLOOR_R_PULLUP,
        .r_series = FLOOR_R_SERIES,
    };
    if (floor_sensor_init(&floor_cfg, &floor_sensor) != ESP_OK) {
        ESP_LOGW(TAG, "No floor sensor found");
    }

    ESP_LOGI(TAG, "Initialize LVGL library");
    lv_init();
    lv_color_t *buf1 = (lv_color_t *)heap_caps_malloc(EXAMPLE_LVGL_BUFF_SIZE * sizeof(lv_color_t), MALLOC_CAP_DMA);
    assert(buf1);
    lv_color_t *buf2 = (lv_color_t *)heap_caps_malloc(EXAMPLE_LVGL_BUFF_SIZE * sizeof(lv_color_t), MALLOC_CAP_DMA);
    assert(buf2);
    lv_disp_draw_buf_init(&disp_buf, buf1, buf2, EXAMPLE_LVGL_BUFF_SIZE);

    ESP_LOGI(TAG, "Register display driver to LVGL");
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = EXAMPLE_LCD_H_RES;
    disp_drv.ver_res = EXAMPLE_LCD_V_RES;
    disp_drv.flush_cb = example_lvgl_flush_cb;
    disp_drv.rounder_cb = example_lvgl_rounder_cb;
    disp_drv.drv_update_cb = example_lvgl_update_cb;
    disp_drv.draw_buf = &disp_buf;
    disp_drv.user_data = panel_handle;
    lv_disp_t *disp = lv_disp_drv_register(&disp_drv);

    ESP_LOGI(TAG, "Install LVGL tick timer");
    const esp_timer_create_args_t lvgl_tick_timer_args = {
        .callback = &example_increase_lvgl_tick,
        .arg = nullptr,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "lvgl_tick",
        .skip_unhandled_events = false,
    };
    esp_timer_handle_t lvgl_tick_timer = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&lvgl_tick_timer_args, &lvgl_tick_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(lvgl_tick_timer, EXAMPLE_LVGL_TICK_PERIOD_MS * 1000));

#if CONFIG_EXAMPLE_LCD_TOUCH_ENABLED
    static lv_indev_drv_t indev_drv;
    lv_indev_drv_init(&indev_drv);
    indev_drv.type = LV_INDEV_TYPE_POINTER;
    indev_drv.disp = disp;
    indev_drv.read_cb = example_lvgl_touch_cb;
    indev_drv.user_data = tp;
    lv_indev_drv_register(&indev_drv);
#else
    (void)disp;
#endif

    #if HF_ws2812
    // led_strip = configure_led();
    #endif
    knob_init(BSP_ENCODER_A, BSP_ENCODER_B);
    button_init(BSP_BTN_PRESS);

    esp_err_t nvs_ret = nvs_flash_init();
    if (nvs_ret == ESP_ERR_NVS_NO_FREE_PAGES || nvs_ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_ret);

    s_event_log.load();
    log_boot();
    timezone_init();
    s_thermostat.load();  // before the screens, which show and edit the schedule
    s_control.load();
    s_fan.load();
    s_trend.load();

    bool net_ok = app_wifi_handler_init();

    {
        const ui_wifi_callbacks_t wifi_cbs = {
            .start              = wifi_prov_start,
            .retry              = wifi_prov_retry,
            .cancel             = wifi_prov_cancel,
            .get_status         = wifi_prov_get_status,
        };
        ui_wifi_register_callbacks(&wifi_cbs);
    }
    menu_init();
    ui_dim_register_callback(set_backlight_brightness);

    lvgl_mux = xSemaphoreCreateMutex();
    assert(lvgl_mux);
    xTaskCreate(example_lvgl_port_task, "LVGL", EXAMPLE_LVGL_TASK_STACK_SIZE, NULL, EXAMPLE_LVGL_TASK_PRIORITY, NULL);

    ESP_LOGI(TAG, "Display LVGL demos");
    if (example_lvgl_lock(-1)) {
        ui_init();
        example_lvgl_unlock();
    }
    thermostat_start();
    if (net_ok)
    {
        web_start();
        s_homekit.start(wifi_handler_is_connected);
    }
}
