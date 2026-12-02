#include "SystemClock.h"

#include <sys/time.h>
#include <time.h>
#include <esp_log.h>

static const char *TAG = "SystemClock";

static constexpr time_t PLAUSIBLE = 1700000000;  // the thermostat also takes earlier times for "not set"

void SystemClock::begin(rv3028_handle_t rtc, bool backup)
{
    m_rtc    = rtc;
    m_backup = rtc && backup;
    if (!rtc)
    {
        ESP_LOGW(TAG, "No real-time clock: after a power cut the schedule has to wait for NTP");
        return;
    }

    time_t    t   = 0;
    esp_err_t err = rv3028_get_time(rtc, &t);
    if (err == ESP_OK && t >= PLAUSIBLE)
    {
        // The chip tells only whole seconds. On average it is half a second later.
        struct timeval tv = {};
        tv.tv_sec         = t;
        tv.tv_usec        = 500000;
        settimeofday(&tv, nullptr);
        m_state  = Rtc::OK;
        m_source = Source::RTC;
        ESP_LOGI(TAG, "Time set from the real-time clock");
        return;
    }
    const bool lost = err == ESP_OK || err == ESP_ERR_INVALID_STATE || err == ESP_ERR_INVALID_RESPONSE;
    m_state         = lost ? Rtc::LOST : Rtc::MISSING;
    ESP_LOGW(TAG, "The real-time clock has no time (%s), waiting for NTP", esp_err_to_name(err));
}

void SystemClock::on_ntp_sync()
{
    m_source  = Source::NTP;
    m_pending = true;
}

void SystemClock::update()
{
    if (!m_rtc || !m_pending.exchange(false))
        return;

    struct timeval tv;
    gettimeofday(&tv, nullptr);
    if (tv.tv_sec < PLAUSIBLE)
        return;
    // Setting the seconds also starts a new one
    esp_err_t err = rv3028_set_time(m_rtc, (time_t)tv.tv_sec + (tv.tv_usec >= 500000));
    if (err == ESP_OK)
    {
        m_state  = Rtc::OK;
        m_failed = false;
        ESP_LOGI(TAG, "Real-time clock set from NTP");
        return;
    }
    m_pending = true;  // again at the next call
    if (!m_failed)
        ESP_LOGW(TAG, "Could not set the real-time clock (%s)", esp_err_to_name(err));
    m_failed = true;
}
