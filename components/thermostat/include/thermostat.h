#pragma once

#include <stdint.h>
#include <functional>
#include <time.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

class Thermostat {
public:
    static constexpr float HYSTERESIS    = 0.5f;
    static constexpr float AWAY_SETPOINT = 7.0f;  // frost protection outside home windows
    static constexpr int   MAX_WINDOWS   = 2;

    enum class DayType : uint8_t { WEEKDAY = 0, WEEKEND = 1 };

    // Stored as NVS blob — do not reorder fields between firmware versions
    struct TimeWindow {
        uint8_t start_h;
        uint8_t start_min;
        uint8_t end_h;
        uint8_t end_min;
        float   setpoint;
        uint8_t enabled;
        uint8_t _pad[3];
    };

    using HeatingCb = std::function<void(bool heating_on)>;

    Thermostat();
    ~Thermostat();

    esp_err_t load();   // load from NVS; saves defaults on first run
    esp_err_t save();   // persist schedule to NVS

    void set_heating_callback(HeatingCb cb);

    // Call periodically with the latest sensor reading.
    // Home/away is derived from the schedule (and any active override).
    // Fires callback on heating state change.
    void update(float current_temp);

    // Schedule configuration — call save() afterwards to persist
    void       set_window(DayType day, int idx, const TimeWindow &w);
    TimeWindow get_window(DayType day, int idx) const;

    // Manually force home mode with a specific setpoint for the given number of hours.
    // Overrides the schedule until the duration expires or clear_override() is called.
    void set_override(float setpoint, float hours);
    void clear_override();
    bool is_override_active() const;

    // Read-only state, updated by update()
    bool  is_away()    const;
    bool  is_heating() const;
    float get_setpoint() const;

private:
    TimeWindow m_windows[2][MAX_WINDOWS];  // [DayType][index]
    bool       m_away;
    bool       m_heating;
    float      m_setpoint;
    HeatingCb  m_cb;
    SemaphoreHandle_t m_mutex;

    time_t m_override_until;    // 0 = no override
    float  m_override_setpoint;

    float resolve_setpoint(int hour, int minute, int wday, time_t now, bool &out_away) const;
    bool  window_active(const TimeWindow &w, int h, int min) const;
};
