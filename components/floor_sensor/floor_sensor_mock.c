// Instead of floor_sensor.c if CONFIG_FLOOR_SENSOR_MOCK is set: no hardware is needed, the readings are made up.
#include "floor_sensor.h"
#include <stdlib.h>
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "floor_sensor";

#define T_MIN    18.0f
#define T_MAX    24.0f
#define PERIOD_S 600  // up and down again

struct floor_sensor_dev_t {
    int64_t start;  // us
};

esp_err_t floor_sensor_init(const floor_sensor_config_t *config, floor_sensor_handle_t *out_handle)
{
    struct floor_sensor_dev_t *h = calloc(1, sizeof(struct floor_sensor_dev_t));
    if (!h)
        return ESP_ERR_NO_MEM;
    h->start = esp_timer_get_time();
    ESP_LOGW(TAG, "SIMULATED floor sensor: the floor temperature is made up (CONFIG_FLOOR_SENSOR_MOCK)");
    *out_handle = h;
    return ESP_OK;
}

esp_err_t floor_sensor_read(floor_sensor_handle_t handle, float *temperature)
{
    const int64_t period = (int64_t)PERIOD_S * 1000000;
    float         x      = (float)((esp_timer_get_time() - handle->start) % period) / period;  // 0...1

    *temperature = T_MIN + (T_MAX - T_MIN) * (x < 0.5f ? 2 * x : 2 - 2 * x);
    return ESP_OK;
}

esp_err_t floor_sensor_delete(floor_sensor_handle_t handle)
{
    free(handle);
    return ESP_OK;
}
