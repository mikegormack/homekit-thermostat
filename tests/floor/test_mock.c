// The simulated floor sensor (CONFIG_FLOOR_SENSOR_MOCK).
#include <math.h>
#include <stdio.h>
#include "floor_sensor.h"
#include "esp_timer.h"
int warned; static int64_t now = 987654321; static int pass, fail;
int64_t esp_timer_get_time(void) { return now; }
static void ck(const char *n, int ok, double x) { if (ok) pass++; else { fail++; printf("FAIL mock: %s (%g)\n", n, x); } }

int main(void)
{
    floor_sensor_config_t cfg = {(void *)0x1234, 10000, 3950, 10000, 100};
    floor_sensor_handle_t h = NULL; float t = 77, last = 0, lo = 99, hi = -99, step = 0; int bad = 0;
    ck("starts without any hardware", floor_sensor_init(&cfg, &h) == ESP_OK && h, 0);
    ck("says that it is made up", warned, warned);
    if (!h) return 1;
    ck("first reading", floor_sensor_read(h, &t) == ESP_OK && fabs(t - 18) < .01, t);
    for (int i = 0; i <= 4320; i++) {  // six hours
        if (floor_sensor_read(h, &t) != ESP_OK || !isfinite(t)) bad++;
        if (i && fabsf(t - last) > step) step = fabsf(t - last);
        last = t; if (t < lo) lo = t; if (t > hi) hi = t; now += 5000000;
    }
    ck("always has a reading", bad == 0, bad);
    ck("lowest", fabs(lo - 18) < .01, lo); ck("highest", fabs(hi - 24) < .01, hi);
    ck("moves slowly", step > 0 && step < .11, step);
    now = 987654321 + 150 * 1000000LL; floor_sensor_read(h, &t); ck("going up", fabs(t - 21) < .01, t);
    now += 300 * 1000000LL; floor_sensor_read(h, &t); ck("going down", fabs(t - 21) < .01, t); now += 5000000; last = t; floor_sensor_read(h, &t); ck("really down", t < last, t);
    now = 987654321 + 600LL * 1000000 * 60000 + 300 * 1000000LL; floor_sensor_read(h, &t); ck("after more than a year", fabs(t - 24) < .01, t);
    ck("deleted", floor_sensor_delete(h) == ESP_OK, 0);
    printf("%d passed, %d failed\n", pass, fail);
    return fail != 0;
}
