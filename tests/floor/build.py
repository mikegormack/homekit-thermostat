"""Runs the real floor sensor driver on a simulated I2C bus."""
import os, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import common
import subprocess
B = os.path.dirname(os.path.abspath(__file__)).replace('\\', '/'); O = common.out('floor'); R = common.ROOT + '/components/floor_sensor/'
F = {'esp_err.h': '''#pragma once
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_INVALID_RESPONSE 0x108
''', 'esp_log.h': '''#pragma once
typedef enum {ESP_LOG_NONE, ESP_LOG_ERROR, ESP_LOG_WARN, ESP_LOG_INFO} esp_log_level_t;
#define ESP_LOGI(t, ...) ((void)(t))
#define ESP_LOGW(t, ...) ((void)(t), warned = 1)
extern int warned;
esp_log_level_t esp_log_level_get(const char *); void esp_log_level_set(const char *, esp_log_level_t);
''', 'esp_check.h': '''#pragma once
#define ESP_RETURN_ON_FALSE(a, e, t, m) do { if (!(a)) return e; } while (0)
''', 'esp_timer.h': '''#pragma once
#include <stdint.h>
int64_t esp_timer_get_time(void);
''', 'driver/i2c_master.h': '''#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
typedef void *i2c_master_bus_handle_t; typedef struct i2c_dev *i2c_master_dev_handle_t;
#define I2C_ADDR_BIT_LEN_7 0
typedef struct { int dev_addr_length; uint16_t device_address; uint32_t scl_speed_hz; } i2c_device_config_t;
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t, const i2c_device_config_t *, i2c_master_dev_handle_t *);
esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t);
esp_err_t i2c_master_receive(i2c_master_dev_handle_t, uint8_t *, size_t, int);
'''}
for p, s in F.items():
    common.write(O + '/stub/' + p, s)


def run(src, exe):
    r = subprocess.run(['gcc', '-std=gnu17', '-O1', '-g', '-Wall', '-Wextra', '-I' + O + '/stub', '-I' + R + 'include', src, B + '/test.c', '-lm', '-static', '-o', exe], capture_output=True, text=True)
    if r.returncode or r.stderr: print(r.stderr)
    if r.returncode: return None
    return subprocess.run([exe], capture_output=True, text=True, timeout=60)


def run_mock(src, exe):
    r = subprocess.run(['gcc', '-std=gnu17', '-O1', '-g', '-Wall', '-Wextra', '-Wno-unused-parameter', '-I' + O + '/stub', '-I' + R + 'include', src, B + '/test_mock.c', '-lm', '-static', '-o', exe], capture_output=True, text=True)
    if r.returncode or r.stderr: print(r.stderr)
    if r.returncode: return None
    return subprocess.run([exe], capture_output=True, text=True, timeout=60)


if __name__ == '__main__':
    t = run(R + 'floor_sensor.c', O + '/test.exe'); m = run_mock(R + 'floor_sensor_mock.c', O + '/test_mock.exe'); print(t.stdout); print(m.stdout); sys.exit(t.returncode or m.returncode)
