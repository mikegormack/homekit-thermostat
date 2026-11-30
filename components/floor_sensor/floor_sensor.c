#include "floor_sensor.h"
#include <math.h>
#include <stdlib.h>
#include "esp_log.h"
#include "esp_check.h"

static const char *TAG = "floor_sensor";

#define SAMPLES    8      // averaged
#define FULL_SCALE 4096.0f
#define R_MIN      50.0f  // below: shorted; above R_MAX: not connected
#define R_MAX      1e6f
#define T25        298.15f
#define T0         273.15f
#define TIMEOUT_MS 20

// The address is part of the order number (MCP3221A0...A7); A5 is the usual one
static const uint8_t s_addrs[] = {0x4D, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4E, 0x4F};

struct floor_sensor_dev_t {
    i2c_master_dev_handle_t dev;
    floor_sensor_config_t   cfg;
};

// Average of several conversions, 0...4095
static esp_err_t read_adc(i2c_master_dev_handle_t dev, float *code)
{
    uint8_t   buf[2 * SAMPLES];
    esp_err_t ret = i2c_master_receive(dev, buf, sizeof(buf), TIMEOUT_MS);
    if (ret != ESP_OK)
        return ret;

    int sum = 0;
    for (int i = 0; i < SAMPLES; i++) {
        if (buf[2 * i] & 0xF0)  // always 0 in what the MCP3221 sends
            return ESP_ERR_INVALID_RESPONSE;
        sum += buf[2 * i] << 8 | buf[2 * i + 1];
    }
    *code = (float)sum / SAMPLES;
    return ESP_OK;
}

static esp_err_t try_address(i2c_master_bus_handle_t bus, uint8_t addr, i2c_master_dev_handle_t *dev)
{
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = addr,
        .scl_speed_hz    = 400 * 1000,
    };
    esp_err_t ret = i2c_master_bus_add_device(bus, &dev_cfg, dev);
    if (ret != ESP_OK)
        return ret;

    float code;
    ret = read_adc(*dev, &code);
    if (ret != ESP_OK)
        i2c_master_bus_rm_device(*dev);
    return ret;
}

esp_err_t floor_sensor_init(const floor_sensor_config_t *config, floor_sensor_handle_t *out_handle)
{
    struct floor_sensor_dev_t *h = calloc(1, sizeof(struct floor_sensor_dev_t));
    ESP_RETURN_ON_FALSE(h, ESP_ERR_NO_MEM, TAG, "no memory");
    h->cfg = *config;

    // No answer at an address is not worth an error message here
    esp_log_level_t level = esp_log_level_get("i2c.master");
    esp_log_level_set("i2c.master", ESP_LOG_NONE);
    esp_err_t ret = ESP_FAIL;
    uint8_t   addr = 0;
    for (size_t i = 0; i < sizeof(s_addrs) && ret != ESP_OK; i++) {
        addr = s_addrs[i];
        ret  = try_address(config->bus, addr, &h->dev);
    }
    esp_log_level_set("i2c.master", level);

    if (ret != ESP_OK) {
        free(h);
        return ESP_ERR_NOT_FOUND;
    }
    ESP_LOGI(TAG, "MCP3221 found at 0x%02x", addr);
    *out_handle = h;
    return ESP_OK;
}

esp_err_t floor_sensor_read(floor_sensor_handle_t handle, float *temperature)
{
    const floor_sensor_config_t *c = &handle->cfg;

    float     code;
    esp_err_t ret = read_adc(handle->dev, &code);
    if (ret != ESP_OK)
        return ret;

    float r = c->r_pullup * code / (FULL_SCALE - code) - c->r_series;
    if (!(r >= R_MIN && r <= R_MAX))
        return ESP_ERR_INVALID_RESPONSE;

    *temperature = 1.0f / (1.0f / T25 + logf(r / c->r25) / c->beta) - T0;
    return ESP_OK;
}

esp_err_t floor_sensor_delete(floor_sensor_handle_t handle)
{
    i2c_master_bus_rm_device(handle->dev);
    free(handle);
    return ESP_OK;
}
