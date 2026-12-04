#pragma once

#include <esp_http_server.h>
#include <functional>

#include "ThermostatControl.h"
#include "TrendLog.h"

class ControlServer
{
public:
    static constexpr int NUM_DAYS    = 2;  // Thermostat::DayType: weekday, weekend
    static constexpr int NUM_WINDOWS = Thermostat::MAX_WINDOWS;

    using Window = Thermostat::TimeWindow;
    using Week   = Window[NUM_DAYS][NUM_WINDOWS];

    std::function<ThermostatControl::Status()>       status;
    std::function<bool()>                            time_from_rtc;  // and not yet confirmed by NTP
    std::function<void(float setpoint, float hours)> override_set;
    std::function<void()>                            override_clear;
    std::function<Window(int day, int idx)>          sched_get;
    std::function<bool(const Week &w)>               sched_set;  // false = could not be saved
    std::function<int()>                             tz_get;
    std::function<void(int idx)>                     tz_set;
    std::function<bool(int idx)>                     sensor_set;  // ThermostatControl::Sensor; false = not stored
    std::function<bool(Thermostat::Mode mode)>       mode_set;    // false = not stored
    std::function<bool(bool on)>                     frost_set;   // false = not stored
    // mode: FanControl::Mode, or -1 = unchanged. limit (%) and minutes: 0 = unchanged. false = not stored
    std::function<bool(int mode, int limit, int minutes)> fan_set;
    std::function<int(char *buf, int len)>           log_get;    // returns bytes written
    std::function<void()>                            log_clear;
    std::function<char *(int hours, size_t *len)>    trend_get;  // see TrendLog::json()
    std::function<bool(int hours, const std::function<bool(const char *, size_t)> &send)> trend_csv;  // see TrendLog::csv()
    std::function<void()>                            trend_clear;

    void start(httpd_handle_t server);  // register handlers on a shared httpd

private:
    static esp_err_t index_handler(httpd_req_t *req);
    static esp_err_t events_handler(httpd_req_t *req);   // /events page
    static esp_err_t status_handler(httpd_req_t *req);
    static esp_err_t override_handler(httpd_req_t *req);
    static esp_err_t override_clear_handler(httpd_req_t *req);
    static esp_err_t sched_get_handler(httpd_req_t *req);
    static esp_err_t sched_post_handler(httpd_req_t *req);
    static esp_err_t tz_get_handler(httpd_req_t *req);
    static esp_err_t tz_post_handler(httpd_req_t *req);
    static esp_err_t sensor_post_handler(httpd_req_t *req);
    static esp_err_t mode_post_handler(httpd_req_t *req);
    static esp_err_t frost_post_handler(httpd_req_t *req);
    static esp_err_t fan_post_handler(httpd_req_t *req);
    static esp_err_t log_handler(httpd_req_t *req);
    static esp_err_t log_clear_handler(httpd_req_t *req);
    static esp_err_t trends_handler(httpd_req_t *req);  // /trends page
    static esp_err_t trend_get_handler(httpd_req_t *req);
    static esp_err_t trend_csv_handler(httpd_req_t *req);
    static esp_err_t trend_clear_handler(httpd_req_t *req);
};
