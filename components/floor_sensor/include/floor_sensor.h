#pragma once

#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

// Floor probe: an NTC thermistor to ground, read by an MCP3221 (12-bit I2C ADC). The ADC measures
// against its own supply, which also feeds the pull-up, so the supply voltage does not matter.
//
//   VCC --- r_pullup ---+--- r_series --- probe --- GND
//                       |
//                      ADC
typedef struct {
    i2c_master_bus_handle_t bus;
    float                   r25;       // of the probe at 25 degC, ohm
    float                   beta;      // of the probe, K
    float                   r_pullup;  // ohm
    float                   r_series;  // ohm
} floor_sensor_config_t;

typedef struct floor_sensor_dev_t *floor_sensor_handle_t;

// Looks for the ADC at all the addresses it is made for. ESP_ERR_NOT_FOUND: there is none.
esp_err_t floor_sensor_init(const floor_sensor_config_t *config, floor_sensor_handle_t *out_handle);

// degrees Celsius. ESP_ERR_INVALID_RESPONSE: the probe is missing, broken or shorted.
esp_err_t floor_sensor_read(floor_sensor_handle_t handle, float *temperature);

esp_err_t floor_sensor_delete(floor_sensor_handle_t handle);

#ifdef __cplusplus
}
#endif
