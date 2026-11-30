#include "Timezones.h"

#include <atomic>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

#include <nvs.h>

struct tz_entry_t
{
    const char *name;
    const char *posix;
};

static constexpr tz_entry_t k_timezones[] = {
    {"UTC", "UTC0"},
    {"London", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Paris", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Moscow", "MSK-3"},
    {"Dubai", "<+04>-4"},
    {"India", "IST-5:30"},
    {"Bangkok", "<+07>-7"},
    {"Singapore", "<+08>-8"},
    {"Tokyo", "JST-9"},
    {"Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
    {"Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
    {"US Eastern", "EST5EDT,M3.2.0,M11.1.0"},
    {"US Central", "CST6CDT,M3.2.0,M11.1.0"},
    {"US Mountain", "MST7MDT,M3.2.0,M11.1.0"},
    {"US Pacific", "PST8PDT,M3.2.0,M11.1.0"},
    {"US Hawaii", "HST10"},
};

static std::atomic<int> s_current{0};

static constexpr int k_tz_count = sizeof(k_timezones) / sizeof(k_timezones[0]);

int timezone_count()
{
    return k_tz_count;
}

const char *timezone_name(int idx)
{
    return (idx < 0 || idx >= k_tz_count) ? k_timezones[0].name : k_timezones[idx].name;
}

const char *timezone_posix(int idx)
{
    return (idx < 0 || idx >= k_tz_count) ? k_timezones[0].posix : k_timezones[idx].posix;
}

int timezone_load()
{
    int32_t      idx = 0;
    nvs_handle_t h;
    if (nvs_open("storage", NVS_READONLY, &h) == ESP_OK)
    {
        nvs_get_i32(h, "tz_idx", &idx);
        nvs_close(h);
    }
    return (idx < 0 || idx >= k_tz_count) ? 0 : (int)idx;
}

int timezone_current()
{
    return s_current;
}

static void timezone_set(int idx)
{
    s_current = idx;
    setenv("TZ", timezone_posix(idx), 1);
    tzset();
}

void timezone_init()
{
    timezone_set(timezone_load());
}

bool timezone_apply(int idx)
{
    if (idx < 0 || idx >= k_tz_count)
        idx = 0;
    timezone_set(idx);
    nvs_handle_t h;
    if (nvs_open("storage", NVS_READWRITE, &h) != ESP_OK)
        return false;
    bool ok = nvs_set_i32(h, "tz_idx", (int32_t)idx) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}
