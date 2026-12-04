#include "FanControl.h"

#include <math.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>

static const char *TAG         = "Fan";
static const char *NVS_NS      = "thermostat";
static const char *NVS_MODE    = "fan_mode";
static const char *NVS_LIMIT   = "fan_limit";
static const char *NVS_MINUTES = "fan_min";

FanControl::FanControl(EventLog &log)
    : m_log(log), m_mutex(xSemaphoreCreateMutex()), m_save_mutex(xSemaphoreCreateMutex())
{
    assert(m_mutex && m_save_mutex);
}

bool FanControl::valid_settings(int limit, int minutes)
{
    return limit >= MIN_LIMIT && limit <= MAX_LIMIT && minutes >= MIN_MINUTES && minutes <= MAX_MINUTES;
}

void FanControl::load()
{
    int32_t      mode = (int32_t)Mode::OFF, limit = DEFAULT_LIMIT, minutes = DEFAULT_MINUTES;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK)
    {
        nvs_get_i32(h, NVS_MODE, &mode);
        nvs_get_i32(h, NVS_LIMIT, &limit);
        nvs_get_i32(h, NVS_MINUTES, &minutes);
        nvs_close(h);
    }
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    if (mode >= 0 && mode < NUM_MODES)
        m_mode = (Mode)mode;
    if (valid_settings(limit, minutes))
    {
        m_limit   = limit;
        m_minutes = minutes;
    }
    xSemaphoreGive(m_mutex);
}

static bool store(const char *key, int32_t value)
{
    bool         ok = false;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK)
    {
        ok = nvs_set_i32(h, key, value) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
    }
    return ok;
}

bool FanControl::set_mode(LogSrc src, Mode mode)
{
    if ((int)mode >= NUM_MODES)
        return false;
    xSemaphoreTake(m_save_mutex, portMAX_DELAY);
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    bool changed = mode != m_mode;
    m_mode       = mode;
    xSemaphoreGive(m_mutex);
    bool ok = store(NVS_MODE, (int32_t)mode);
    xSemaphoreGive(m_save_mutex);

    if (changed)
        m_log.add(src, LogEvt::FAN_MODE, (uint16_t)mode);
    return ok;
}

bool FanControl::set_settings(LogSrc src, int limit, int minutes)
{
    if (!valid_settings(limit, minutes))
        return false;
    xSemaphoreTake(m_save_mutex, portMAX_DELAY);
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    bool changed = limit != m_limit || minutes != m_minutes;
    m_limit      = limit;
    m_minutes    = minutes;
    xSemaphoreGive(m_mutex);
    bool ok = store(NVS_LIMIT, limit) && store(NVS_MINUTES, minutes);
    xSemaphoreGive(m_save_mutex);

    if (changed)
        m_log.add(src, LogEvt::FAN_SETTINGS, (uint16_t)(limit * 256 + minutes));
    return ok;
}

uint32_t FanControl::remaining_s(int64_t now) const
{
    if (!m_run_until || m_run_until <= now)
        return 0;
    return (uint32_t)((m_run_until - now + 999999) / 1000000);
}

void FanControl::update(bool humidity_ok, float humidity)
{
    const int64_t now = esp_timer_get_time();

    xSemaphoreTake(m_mutex, portMAX_DELAY);
    bool on = false;
    switch (m_mode)
    {
        case Mode::OFF:
        case Mode::ON:
            m_run_until = 0;
            m_armed     = true;  // automatic, when it is selected, starts a run if it is humid
            on          = m_mode == Mode::ON;
            break;

        case Mode::AUTO:
            if (humidity_ok && humidity < m_limit - HYSTERESIS)
                m_armed = true;
            if (humidity_ok && m_armed && humidity >= m_limit)
            {
                m_armed     = false;
                m_run_until = now + (int64_t)m_minutes * 60 * 1000000;
            }
            if (m_run_until && now >= m_run_until)
                m_run_until = 0;
            on = m_run_until != 0;
            break;
    }
    const bool changed = on != m_running;
    m_running          = on;
    xSemaphoreGive(m_mutex);

    if (!changed)
        return;
    ESP_LOGI(TAG, "Fan %s", on ? "on" : "off");
    m_log.add(LogSrc::SYSTEM, on ? LogEvt::FAN_ON : LogEvt::FAN_OFF,
              humidity_ok ? (uint16_t)(int16_t)lroundf(humidity * 10.0f) : EventLog::NO_READING);
    if (m_output)
        m_output(on);
}

FanControl::Status FanControl::status() const
{
    const int64_t now = esp_timer_get_time();
    Status        st;
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    st.mode        = m_mode;
    st.running     = m_running;
    st.remaining_s = m_running ? remaining_s(now) : 0;
    st.limit       = m_limit;
    st.minutes     = m_minutes;
    st.armed       = m_armed;
    xSemaphoreGive(m_mutex);
    return st;
}
