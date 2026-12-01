// The real floor_sensor.c on a simulated I2C bus with an MCP3221 and the board's divider.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "floor_sensor.h"
int warned;
#include "esp_log.h"

struct i2c_dev { int addr; uint32_t hz; };
static int    adc_addr = 0x4D, n_dev, n_rx, n_other, last_timeout, junk, rx_fail, lvl = ESP_LOG_INFO, errors_logged, add_fail, seq;
static int    codes[64], n_codes;  // given out in turn
static size_t last_len;

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus, const i2c_device_config_t *c, i2c_master_dev_handle_t *out)
{
    if (bus != (void *)0x1234) return ESP_FAIL;
    if (add_fail && add_fail-- == 1) return ESP_ERR_NO_MEM;
    if (c->dev_addr_length != I2C_ADDR_BIT_LEN_7) abort();
    *out = malloc(sizeof(struct i2c_dev)); (*out)->addr = c->device_address; (*out)->hz = c->scl_speed_hz; n_dev++;
    return ESP_OK;
}
esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t d) { free(d); n_dev--; return ESP_OK; }
esp_err_t i2c_master_receive(i2c_master_dev_handle_t d, uint8_t *b, size_t n, int timeout)
{
    n_rx++; last_timeout = timeout; last_len = n;
    if (d->addr == 0x76 || d->addr == 0x52) n_other++;
    if (d->addr != adc_addr || rx_fail) { if (lvl >= ESP_LOG_ERROR) errors_logged++; return ESP_ERR_INVALID_STATE; }
    for (size_t i = 0; i + 1 < n; i += 2) { int c = codes[seq++ % n_codes]; b[i] = c >> 8 | (junk && i == 4 ? junk : 0); b[i + 1] = c & 255; }
    return ESP_OK;
}
esp_log_level_t esp_log_level_get(const char *t) { return strcmp(t, "i2c.master") ? ESP_LOG_INFO : lvl; }
void esp_log_level_set(const char *t, esp_log_level_t l) { if (!strcmp(t, "i2c.master")) lvl = l; }

static int ok, bad;
static void ck(const char *name, int cond, double info) { cond ? ok++ : bad++; printf("%s %s", cond ? "ok  " : "FAIL", name); if (!cond) printf("  %g", info); putchar('\n'); }
static void set(int c) { codes[0] = c; n_codes = 1; seq = 0; }
static double r_of(double t, double r25, double beta) { return r25 * exp(beta * (1 / (t + 273.15) - 1 / 298.15)); }
static int    code_of(double r, double pull, double ser) { double x = 4096 * (r + ser) / (r + ser + pull); int c = (int)floor(x); return c > 4095 ? 4095 : c; }

int main(void)
{
    floor_sensor_config_t cfg = {(void *)0x1234, 10000, 3950, 10000, 100};
    floor_sensor_handle_t h = NULL; float t;
    set(2000);
    ck("found at the usual address", floor_sensor_init(&cfg, &h) == ESP_OK && h && n_dev == 1 && n_rx == 1, n_rx);
    ck("log level is restored", lvl == ESP_LOG_INFO, lvl);
    floor_sensor_delete(h); ck("delete removes the device", n_dev == 0, n_dev);
    for (adc_addr = 0x48; adc_addr <= 0x4F; adc_addr++) {
        char n[48]; h = NULL; sprintf(n, "found at 0x%02x, nothing left over", adc_addr);
        ck(n, floor_sensor_init(&cfg, &h) == ESP_OK && h && n_dev == 1, n_dev); floor_sensor_delete(h);
    }
    for (int a = 0x47; a <= 0x50; a += 9) { adc_addr = a; h = (void *)7; ck("not found outside its range", floor_sensor_init(&cfg, &h) == ESP_ERR_NOT_FOUND && h == (void *)7 && n_dev == 0, a); }
    ck("silent while searching", errors_logged == 0 && lvl == ESP_LOG_INFO, errors_logged);
    ck("other parts on the bus are left alone", n_other == 0, n_other);
    adc_addr = 0x48; junk = 0x10; ck("something else at that address is refused", floor_sensor_init(&cfg, &h) == ESP_ERR_NOT_FOUND && n_dev == 0, n_dev); junk = 0;
    adc_addr = 0x4D; add_fail = 1; n_rx = 0; ck("no memory for one address: no crash", floor_sensor_init(&cfg, &h) == ESP_ERR_NOT_FOUND && n_dev == 0, n_dev);
    h = NULL; adc_addr = 0x4D; if (floor_sensor_init(&cfg, &h) != ESP_OK) { puts("FAIL init"); return 1; }
    n_rx = 0;

    // the whole range against the physics, with the ADC's rounding
    double worst = 0; int fails = 0;
    for (double T = -19.5; T <= 60; T += .25) {
        set(code_of(r_of(T, 10000, 3950), 10000, 100));
        if (floor_sensor_read(h, &t) != ESP_OK) { fails++; continue; }
        if (fabs(t - T) > worst) worst = fabs(t - T);
    }
    ck("reads -19.5...60 degrees", fails == 0, fails); ck("within 0.1 degrees", worst < .1, worst); printf("     worst error %.3f\n", worst);
    ck("bounded wait, whole conversions", last_timeout > 0 && last_timeout <= 100 && last_len % 2 == 0 && last_len >= 8, last_timeout);
    set(code_of(10000, 10000, 100)); floor_sensor_read(h, &t); ck("10 kOhm is 25 degrees", fabs(t - 25) < .05, t);
    // by hand: 32650 ohm is 0 degrees for this probe (10000 * exp(3950 * (1/273.15 - 1/298.15)) = 33620)
    set(code_of(33620, 10000, 100)); floor_sensor_read(h, &t); ck("33.6 kOhm is 0 degrees", fabs(t) < .05, t);
    set(code_of(5310, 10000, 100)); floor_sensor_read(h, &t); ck("5.31 kOhm is 40 degrees", fabs(t - 40) < .1, t);
    set(code_of(33620, 10000, 100)); floor_sensor_read(h, &t); float cold = t; set(code_of(5310, 10000, 100)); floor_sensor_read(h, &t); ck("hotter means less resistance", t > cold, t);

    // averaging
    int c25 = code_of(10000, 10000, 100);
    for (int i = 0; i < 8; i++) codes[i] = c25 + (i % 2 ? 40 : -40);
    n_codes = 8; seq = 0; floor_sensor_read(h, &t); ck("noise is averaged out", fabs(t - 25) < .05, t);
    for (int i = 0; i < 8; i++) codes[i] = c25;
    codes[0] = c25 + 80; seq = 0; floor_sensor_read(h, &t); float a = t; codes[0] = c25; codes[7] = c25 + 80; seq = 0; floor_sensor_read(h, &t);
    ck("every sample counts the same", fabs(a - t) < .01 && fabs(t - 25) > .1 && fabs(t - 25) < .4, t);
    for (int i = 0; i < 8; i++) codes[i] = c25 & ~0xFF;
    n_codes = 1; seq = 0; codes[0] = 0x0801; floor_sensor_read(h, &t); a = t; set(0x08FF); floor_sensor_read(h, &t); ck("low byte counts", fabs(a - t) > 2, a - t);

    // faults
    set(4095); t = 77; ck("probe not connected", floor_sensor_read(h, &t) == ESP_ERR_INVALID_RESPONSE && t == 77, t);
    set(4090); ck("as good as not connected", floor_sensor_read(h, &t) != ESP_OK || t < -20, t);
    set(code_of(2e6, 10000, 100)); ck("2 MOhm (damp, broken cable)", floor_sensor_read(h, &t) != ESP_OK, t);
    set(0); ck("input shorted to ground", floor_sensor_read(h, &t) == ESP_ERR_INVALID_RESPONSE, t);
    for (int c = 0; c <= code_of(40, 10000, 100); c++) { set(c); if (floor_sensor_read(h, &t) == ESP_OK) { fails++; } }
    ck("probe shorted", fails == 0, fails);
    for (int c = 0; c <= 4095; c++) { set(c); if (floor_sensor_read(h, &t) == ESP_OK && !isfinite(t)) fails++; }
    ck("never a nonsense number at any code", fails == 0, fails);
    set(c25); junk = 0xF0; t = 77; ck("bits that should be 0 are set", floor_sensor_read(h, &t) == ESP_ERR_INVALID_RESPONSE && t == 77, t);
    junk = 0x10; ck("even one of them", floor_sensor_read(h, &t) == ESP_ERR_INVALID_RESPONSE, t); junk = 0;
    rx_fail = 1; ck("bus error is passed on", floor_sensor_read(h, &t) == ESP_ERR_INVALID_STATE && t == 77, t); rx_fail = 0;
    ck("and works again", floor_sensor_read(h, &t) == ESP_OK && fabs(t - 25) < .05, t);
    floor_sensor_delete(h);

    // other parts fitted
    floor_sensor_config_t c2 = {(void *)0x1234, 12000, 3435, 4700, 1000}; floor_sensor_init(&c2, &h);
    for (int i = 0; i < 4; i++) { double T = -5 + 15 * i; set(code_of(r_of(T, 12000, 3435), 4700, 1000)); floor_sensor_read(h, &t); ck("another probe and other resistors", fabs(t - T) < .15, t - T); }
    floor_sensor_delete(h); ck("nothing left on the bus", n_dev == 0, n_dev);
    printf("%d passed, %d failed\n", ok, bad);
    return bad ? 1 : 0;
}
