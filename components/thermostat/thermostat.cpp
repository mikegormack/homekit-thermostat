#include "thermostat.h"
#include <math.h>
#include <string.h>
#include "nvs.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"

static const char *TAG           = "thermostat";
static const char *NVS_NS        = "thermostat";
static const char *NVS_KEY_SCHED = "sched";

static constexpr time_t TIME_VALID_AFTER = 1700000000;  // earlier: the clock has not been set yet
static constexpr float  DEFAULT_SETPOINT = 20.0f;

Thermostat::Thermostat()
    : m_away(false), m_heating(false), m_setpoint(AWAY_SETPOINT), m_schedule_setpoint(NAN),
      m_override_until(0), m_override_setpoint(0.0f), m_mode(Mode::SCHEDULE), m_frost(true)
{
    memset(m_windows, 0, sizeof(m_windows));
    for (auto &day : m_windows)
        for (auto &w : day)
            w.setpoint = DEFAULT_SETPOINT;
    m_mutex = xSemaphoreCreateMutex();
    m_save_mutex = xSemaphoreCreateMutex();
    assert(m_mutex && m_save_mutex);
}

Thermostat::~Thermostat()
{
    vSemaphoreDelete(m_mutex);
    vSemaphoreDelete(m_save_mutex);
}

void Thermostat::set_heating_callback(HeatingCb cb)
{
    m_cb = cb;
}

void Thermostat::set_window(DayType day, int idx, const TimeWindow &w)
{
    if (idx < 0 || idx >= MAX_WINDOWS) return;
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    m_windows[(int)day][idx] = w;
    xSemaphoreGive(m_mutex);
}

Thermostat::TimeWindow Thermostat::get_window(DayType day, int idx) const
{
    if (idx < 0 || idx >= MAX_WINDOWS) return TimeWindow{};
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    TimeWindow w = m_windows[(int)day][idx];
    xSemaphoreGive(m_mutex);
    return w;
}

bool Thermostat::set_schedule_setpoint(float setpoint)
{
    bool changed = false;
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    for (auto &day : m_windows)
        for (auto &w : day)
            if (w.enabled && w.setpoint != setpoint) {
                w.setpoint = setpoint;
                changed    = true;
            }
    if (changed) {  // visible at once; heating follows on the next update()
        m_schedule_setpoint = setpoint;
        if (m_mode == Mode::SCHEDULE && m_override_until == 0 && !m_away)
            m_setpoint = setpoint;
    }
    xSemaphoreGive(m_mutex);
    return changed;
}

void Thermostat::set_mode(Mode mode, bool keep_override)
{
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    m_mode = mode;
    if (!keep_override)
        m_override_until = 0;
    xSemaphoreGive(m_mutex);
}

void Thermostat::set_frost(bool on)
{
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    m_frost = on;
    xSemaphoreGive(m_mutex);
}

void Thermostat::set_override(float setpoint, float hours)
{
    if (setpoint < MIN_SETPOINT) setpoint = MIN_SETPOINT;
    if (setpoint > MAX_SETPOINT) setpoint = MAX_SETPOINT;
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    m_override_setpoint = setpoint;
    m_override_until    = esp_timer_get_time() + (int64_t)(hours * 3600.0f) * 1000000;
    m_setpoint          = setpoint;  // visible at once; heating follows on the next update()
    m_away              = false;
    xSemaphoreGive(m_mutex);
}

void Thermostat::clear_override()
{
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    m_override_until = 0;
    xSemaphoreGive(m_mutex);
}

bool Thermostat::is_override_active() const
{
    return get_status().override_active;
}

Thermostat::Status Thermostat::get_status() const
{
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    int64_t left = m_override_until ? m_override_until - esp_timer_get_time() : 0;
    Status  s    = {};
    s.heating              = m_heating;
    s.away                 = m_away;
    s.override_active      = left > 0;
    s.override_remaining_s = left > 0 ? (uint32_t)(left / 1000000) : 0;
    s.setpoint             = m_setpoint;
    s.time_valid           = time(NULL) >= TIME_VALID_AFTER;
    s.mode                 = m_mode;
    s.frost                = m_frost;
    s.off                  = m_mode == Mode::OFF && !s.override_active;
    s.schedule_setpoint    = m_schedule_setpoint;
    xSemaphoreGive(m_mutex);
    return s;
}

bool  Thermostat::is_away()    const { return get_status().away; }
bool  Thermostat::is_heating() const { return get_status().heating; }
float Thermostat::get_setpoint() const { return get_status().setpoint; }

// A window that wraps midnight belongs to the day it starts on: its later part is tested against
// yesterday's windows (from_yesterday), its earlier part against today's.
bool Thermostat::window_active(const TimeWindow &w, int h, int min, bool from_yesterday) const
{
    if (!w.enabled) return false;
    int now   = h * 60 + min;
    int start = w.start_h * 60 + w.start_min;
    int end   = w.end_h   * 60 + w.end_min;
    if (from_yesterday)
        return start > end && now < end;
    if (start <= end)
        return now >= start && now < end;
    return now >= start;  // wraps midnight
}

static bool is_weekend(int wday)
{
    return wday % 7 == 0 || wday % 7 == 6;
}

const Thermostat::TimeWindow *Thermostat::active_window(int hour, int minute, int wday) const
{
    for (int back = 0; back <= 1; back++) {
        for (const TimeWindow &w : m_windows[is_weekend(wday + 7 - back)])
            if (window_active(w, hour, minute, back == 1))
                return &w;
    }
    return nullptr;
}

// The one that starts next. One that ends when it starts is never active, so that does not count.
const Thermostat::TimeWindow *Thermostat::next_window(int hour, int minute, int wday) const
{
    for (int ahead = 0; ahead < 7; ahead++) {
        const TimeWindow *next  = nullptr;
        int               first = 0;
        for (const TimeWindow &w : m_windows[is_weekend(wday + ahead)]) {
            int start = w.start_h * 60 + w.start_min;
            if (!w.enabled || start == w.end_h * 60 + w.end_min || (ahead == 0 && start <= hour * 60 + minute))
                continue;
            if (!next || start < first) {
                next  = &w;
                first = start;
            }
        }
        if (next)
            return next;
    }
    return nullptr;
}

// out_heat = false: no heating at all, whatever the temperature
float Thermostat::resolve_setpoint(int hour, int minute, int wday, bool time_valid, bool &out_away,
                                   bool &out_heat) const
{
    out_heat = true;

    // Manual override takes priority over the mode (evaluate() clears it when it runs out)
    if (m_override_until > 0) {
        out_away = false;
        return m_override_setpoint;
    }

    if (m_mode == Mode::OFF) {
        out_away = true;
        out_heat = m_frost;
        return FROST_SETPOINT;
    }
    if (m_mode == Mode::AWAY) {
        out_away = true;
        return AWAY_SETPOINT;
    }

    // Without the time of day only frost protection is possible
    if (!time_valid) {
        out_away = true;
        return AWAY_SETPOINT;
    }

    const TimeWindow *w = active_window(hour, minute, wday);
    out_away = !w;
    return w ? w->setpoint : AWAY_SETPOINT;
}

bool Thermostat::update(float current_temp)
{
    return evaluate(&current_temp);
}

bool Thermostat::update_no_sensor()
{
    return evaluate(nullptr);
}

bool Thermostat::evaluate(const float *temp)
{
    xSemaphoreTake(m_mutex, portMAX_DELAY);

    time_t   now_t = time(NULL);
    struct tm t    = {};
    localtime_r(&now_t, &t);

    bool expired = m_override_until > 0 && esp_timer_get_time() >= m_override_until;
    if (expired)
        m_override_until = 0;

    bool new_away  = false;
    bool heat      = false;
    m_setpoint     = resolve_setpoint(t.tm_hour, t.tm_min, t.tm_wday, now_t >= TIME_VALID_AFTER, new_away, heat);
    m_away         = new_away;

    const TimeWindow *w = active_window(t.tm_hour, t.tm_min, t.tm_wday);
    if (!w)
        w = next_window(t.tm_hour, t.tm_min, t.tm_wday);
    m_schedule_setpoint = w ? w->setpoint : NAN;

    bool new_heating = m_heating;
    if (!temp || !heat) {
        new_heating = false;
    } else if (m_heating) {
        if (*temp >= m_setpoint)
            new_heating = false;
    } else {
        if (*temp < (m_setpoint - HYSTERESIS))
            new_heating = true;
    }

    bool changed = (new_heating != m_heating);
    m_heating    = new_heating;

    HeatingCb cb = m_cb;
    xSemaphoreGive(m_mutex);

    if (changed && cb)
        cb(new_heating);
    return expired;
}

esp_err_t Thermostat::load()
{
    nvs_handle_t h;
    esp_err_t ret = nvs_open(NVS_NS, NVS_READONLY, &h);
    if (ret == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "No saved config, writing defaults");
        return save();
    }
    ESP_RETURN_ON_ERROR(ret, TAG, "nvs_open failed");

    size_t sz = sizeof(m_windows);
    if (nvs_get_blob(h, NVS_KEY_SCHED, m_windows, &sz) != ESP_OK)
        ESP_LOGW(TAG, "schedule blob not found in NVS");

    nvs_close(h);
    ESP_LOGI(TAG, "Config loaded from NVS");
    return ESP_OK;
}

esp_err_t Thermostat::save()
{
    nvs_handle_t h;
    ESP_RETURN_ON_ERROR(nvs_open(NVS_NS, NVS_READWRITE, &h), TAG, "nvs_open failed");

    // Otherwise a slower save from another task could store an older copy last
    xSemaphoreTake(m_save_mutex, portMAX_DELAY);

    TimeWindow windows[2][MAX_WINDOWS];
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    memcpy(windows, m_windows, sizeof(windows));
    xSemaphoreGive(m_mutex);

    esp_err_t ret = nvs_set_blob(h, NVS_KEY_SCHED, windows, sizeof(windows));
    if (ret == ESP_OK) ret = nvs_commit(h);
    xSemaphoreGive(m_save_mutex);
    nvs_close(h);

    if (ret != ESP_OK)
        ESP_LOGE(TAG, "NVS save failed: %s", esp_err_to_name(ret));
    else
        ESP_LOGI(TAG, "Config saved to NVS");
    return ret;
}
