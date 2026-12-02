#pragma once

#include <stdbool.h>
#include <time.h>

#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

// Micro Crystal RV-3028-C7 real-time clock, with a supercap on VBACKUP that is charged by the board (3.3 V
// through a diode and a resistor). It counts UTC, from 2000 to 2099.
typedef struct rv3028_dev_t *rv3028_handle_t;

// Also sets up the switchover to the supercap, which is off when the chip is delivered. The setting is stored in
// the chip's EEPROM, which is only written if it differs. If that fails the clock can be used all the same
// (*backup = false); it is tried again at the next start.
// ESP_ERR_NOT_FOUND: there is no such chip.
esp_err_t rv3028_init(i2c_master_bus_handle_t bus, rv3028_handle_t *out_handle, bool *backup);

// ESP_ERR_INVALID_STATE: the chip was without power, or has never been set. ESP_ERR_INVALID_RESPONSE: no valid time.
esp_err_t rv3028_get_time(rv3028_handle_t handle, time_t *t);

esp_err_t rv3028_set_time(rv3028_handle_t handle, time_t t);

esp_err_t rv3028_delete(rv3028_handle_t handle);

#ifdef __cplusplus
}
#endif
