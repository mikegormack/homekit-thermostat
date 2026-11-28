#pragma once

#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BME280_I2C_ADDR_DEFAULT  0x76
#define BME280_I2C_ADDR_ALT      0x77

typedef struct {
    i2c_master_bus_handle_t bus;
    uint8_t                 dev_addr;
} bme280_config_t;

typedef struct {
    float temperature;  // degrees Celsius
    float pressure;     // hPa
    float humidity;     // %RH
} bme280_data_t;

typedef struct bme280_dev_t *bme280_handle_t;

esp_err_t bme280_init(const bme280_config_t *config, bme280_handle_t *out_handle);
esp_err_t bme280_read(bme280_handle_t handle, bme280_data_t *data);
esp_err_t bme280_delete(bme280_handle_t handle);

#ifdef __cplusplus
}
#endif
