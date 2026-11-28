#include "thermostat.h"
#include <string.h>
#include "nvs.h"
#include "esp_log.h"
#include "esp_check.h"

static const char *TAG           = "thermostat";
static const char *NVS_NS        = "thermostat";
static const char *NVS_KEY_SCHED = "sched";

Thermostat::Thermostat()
    : m_away(false), m_heating(false), m_setpoint(AWAY_SETPOINT),
      m_override_until(0), m_override_setpoint(0.0f)
{
    memset(m_windows, 0, sizeof(m_windows));
    m_mutex = xSemaphoreCreateMutex();
    assert(m_mutex);
}

Thermostat::~Thermostat()
{
    vSemaphoreDelete(m_mutex);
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

void Thermostat::set_override(float setpoint, float hours)
{
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    m_override_setpoint = setpoint;
    m_override_until    = time(NULL) + (time_t)(hours * 3600.0f);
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
    return m_override_until > 0 && time(NULL) < m_override_until;
}

bool  Thermostat::is_away()    const { return m_away; }
bool  Thermostat::is_heating() const { return m_heating; }
float Thermostat::get_setpoint() const { return m_setpoint; }

bool Thermostat::window_active(const TimeWindow &w, int h, int min) const
{
    if (!w.enabled) return false;
    int now   = h * 60 + min;
    int start = w.start_h * 60 + w.start_min;
    int end   = w.end_h   * 60 + w.end_min;
    if (start <= end)
        return now >= start && now < end;
    return now >= start || now < end;  // wraps midnight
}

float Thermostat::resolve_setpoint(int hour, int minute, int wday, time_t now, bool &out_away) const
{
    // Manual override takes priority over the schedule
    if (m_override_until > 0 && now < m_override_until) {
        out_away = false;
        return m_override_setpoint;
    }

    DayType day = (wday == 0 || wday == 6) ? DayType::WEEKEND : DayType::WEEKDAY;

    for (int i = 0; i < MAX_WINDOWS; i++) {
        const TimeWindow &w = m_windows[(int)day][i];
        if (window_active(w, hour, minute)) {
            out_away = false;
            return w.setpoint;
        }
    }

    out_away = true;
    return AWAY_SETPOINT;
}

void Thermostat::update(float current_temp)
{
    xSemaphoreTake(m_mutex, portMAX_DELAY);

    time_t   now_t = time(NULL);
    struct tm t    = {};
    localtime_r(&now_t, &t);

    bool new_away  = false;
    m_setpoint     = resolve_setpoint(t.tm_hour, t.tm_min, t.tm_wday, now_t, new_away);
    m_away         = new_away;

    bool new_heating = m_heating;
    if (m_heating) {
        if (current_temp >= m_setpoint)
            new_heating = false;
    } else {
        if (current_temp < (m_setpoint - HYSTERESIS))
            new_heating = true;
    }

    bool changed = (new_heating != m_heating);
    m_heating    = new_heating;

    HeatingCb cb = m_cb;
    xSemaphoreGive(m_mutex);

    if (changed && cb)
        cb(m_heating);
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

    esp_err_t ret = nvs_set_blob(h, NVS_KEY_SCHED, m_windows, sizeof(m_windows));
    if (ret == ESP_OK) ret = nvs_commit(h);
    nvs_close(h);

    if (ret != ESP_OK)
        ESP_LOGE(TAG, "NVS save failed: %s", esp_err_to_name(ret));
    else
        ESP_LOGI(TAG, "Config saved to NVS");
    return ret;
}
