"""Runs the real RTC driver and the real SystemClock with a simulated RV-3028-C7, including power cuts."""
import os, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import common
import subprocess
B = os.path.dirname(os.path.abspath(__file__)).replace('\\', '/'); O = common.out('rtc'); R = common.ROOT + '/'
DRIVER, CLOCK = 'components/rv3028/rv3028.c', 'main/SystemClock.cpp'
F = {'esp_err.h': '''#pragma once
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_TIMEOUT 0x107
#define ESP_ERR_INVALID_RESPONSE 0x108
static inline const char *esp_err_to_name(esp_err_t e) { return e ? "error" : "ok"; }
''', 'esp_log.h': '''#pragma once
#include <stdint.h>
#include <stdarg.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {ESP_LOG_NONE, ESP_LOG_ERROR, ESP_LOG_WARN, ESP_LOG_INFO} esp_log_level_t;
void host_log(char level, const char *tag, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
esp_log_level_t esp_log_level_get(const char *); void esp_log_level_set(const char *, esp_log_level_t);
#ifdef __cplusplus
}
#endif
#define ESP_LOGI(t, ...) host_log('I', t, __VA_ARGS__)
#define ESP_LOGW(t, ...) host_log('W', t, __VA_ARGS__)
#define ESP_LOGE(t, ...) host_log('E', t, __VA_ARGS__)
''', 'esp_check.h': '''#pragma once
#define ESP_RETURN_ON_ERROR(x, t, ...) do { esp_err_t e_ = (x); if (e_) return e_; } while (0)
#define ESP_RETURN_ON_FALSE(a, e, t, ...) do { if (!(a)) return e; } while (0)
''', 'freertos/FreeRTOS.h': '''#pragma once
#include <stdint.h>
typedef uint32_t TickType_t;
#define pdMS_TO_TICKS(ms) ((TickType_t)((ms) / 10))
''', 'freertos/task.h': '''#pragma once
#include "freertos/FreeRTOS.h"
#ifdef __cplusplus
extern "C"
#endif
void vTaskDelay(TickType_t ticks);
''', 'driver/i2c_master.h': '''#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
typedef void *i2c_master_bus_handle_t; typedef struct i2c_dev *i2c_master_dev_handle_t;
#define I2C_ADDR_BIT_LEN_7 0
typedef struct { int dev_addr_length; uint16_t device_address; uint32_t scl_speed_hz; } i2c_device_config_t;
#ifdef __cplusplus
extern "C" {
#endif
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t, const i2c_device_config_t *, i2c_master_dev_handle_t *);
esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t);
esp_err_t i2c_master_transmit(i2c_master_dev_handle_t, const uint8_t *, size_t, int);
esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t, const uint8_t *, size_t, uint8_t *, size_t, int);
#ifdef __cplusplus
}
#endif
''', 'faketime.h': '''#pragma once
#include <sys/time.h>
#include <time.h>
extern "C" int host_settimeofday(const struct timeval *, const void *); extern "C" int host_gettimeofday(struct timeval *, void *);
#define settimeofday host_settimeofday
#define gettimeofday host_gettimeofday
'''}


def prepare():
    for p, s in F.items():
        common.write(O + '/stub/' + p, s)


def run(driver, clock, d):
    """The program, or None if it cannot be built. Objects and program go to the folder d."""
    inc = ['-I' + O + '/stub', '-I' + R + 'main', '-I' + R + 'components/rv3028/include', '-D_POSIX_THREAD_SAFE_FUNCTIONS', '-O1', '-g', '-Wall', '-Wextra']
    for cmd in (['gcc', '-std=gnu17', '-c', *inc, driver, '-o', d + '/rv3028.o'],
                ['g++', '-std=c++20', '-c', *inc, '-include', O + '/stub/faketime.h', clock, '-o', d + '/clock.o'],
                ['g++', '-std=c++20', *inc, B + '/test.cpp', d + '/rv3028.o', d + '/clock.o', '-static', '-o', d + '/rtc.exe']):
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.stderr: print(r.stderr)
        if r.returncode: return None
    return subprocess.run([d + '/rtc.exe'], capture_output=True, text=True, timeout=60)


if __name__ == '__main__':
    prepare(); t = run(R + DRIVER, R + CLOCK, O)
    if not t: sys.exit(1)
    print(t.stdout); sys.exit(t.returncode)
