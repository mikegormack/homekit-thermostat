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
    static constexpr float FROST_SETPOINT = 7.0f;  // frost protection while the thermostat is off
    static constexpr float MIN_SETPOINT  = 5.0f;
    static constexpr float MAX_SETPOINT  = 35.0f;
    static constexpr int   MAX_WINDOWS   = 2;

    enum class DayType : uint8_t { WEEKDAY = 0, WEEKEND = 1 };

    // What applies while there is no override. Stored in NVS and in the event log: do not renumber
    enum class Mode : uint8_t { SCHEDULE = 0, AWAY = 1, OFF = 2 };
    static constexpr int NUM_MODES = 3;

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

    // Consistent snapshot of the state
    struct Status {
        bool     heating;
        bool     away;
        bool     override_active;
        uint32_t override_remaining_s;
        float    setpoint;
        bool     time_valid;  // the clock has been set; until then the schedule is not used
        Mode     mode;
        bool     frost;       // setting: frost protection while off
        bool     off;         // off now, so without frost protection the set point has no effect
        float    schedule_setpoint;  // of the window of the schedule that is active, or else starts next, whatever
                                     // the mode is. NAN = there is none
    };

    using HeatingCb = std::function<void(bool heating_on)>;

    Thermostat();
    ~Thermostat();

    esp_err_t load();   // load from NVS; saves defaults on first run
    esp_err_t save();   // persist schedule to NVS

    void set_heating_callback(HeatingCb cb);

    // Call periodically with the latest sensor reading.
    // Home/away is derived from the schedule (and any active override).
    // Fires callback on heating state change. Returns true if an override ran out.
    bool update(float current_temp);

    // Call instead of update() when there is no usable reading: heating is forced off.
    bool update_no_sensor();

    // Schedule configuration — call save() afterwards to persist
    void       set_window(DayType day, int idx, const TimeWindow &w);
    TimeWindow get_window(DayType day, int idx) const;

    // Of all windows that are enabled. Returns true if that changed anything, which is then to be saved.
    bool set_schedule_setpoint(float setpoint);

    // Takes effect with the next update(). set_mode() ends an override: "off" has to mean off. Unless it is
    // to be kept, e.g. because the away mode ends when someone comes home, who may have set it already.
    void set_mode(Mode mode, bool keep_override = false);
    void set_frost(bool on);

    // Manually force home mode with a specific setpoint for the given number of hours, whatever the mode is
    // (also if it is off). Ends when the duration expires or with clear_override() or set_mode().
    // The set point is limited to MIN..MAX_SETPOINT.
    void set_override(float setpoint, float hours);
    void clear_override();
    bool is_override_active() const;

    // Read-only state, updated by update()
    Status get_status() const;
    bool  is_away()    const;
    bool  is_heating() const;
    float get_setpoint() const;

private:
    TimeWindow m_windows[2][MAX_WINDOWS];  // [DayType][index]
    bool       m_away;
    bool       m_heating;
    float      m_setpoint;
    float      m_schedule_setpoint;
    HeatingCb  m_cb;
    SemaphoreHandle_t m_mutex;
    SemaphoreHandle_t m_save_mutex;

    int64_t m_override_until;   // esp_timer time (us), unaffected by clock changes; 0 = no override
    float   m_override_setpoint;

    Mode m_mode;
    bool m_frost;

    bool  evaluate(const float *temp);
    float resolve_setpoint(int hour, int minute, int wday, bool time_valid, bool &out_away, bool &out_heat) const;
    bool  window_active(const TimeWindow &w, int h, int min, bool from_yesterday) const;
    const TimeWindow *active_window(int h, int min, int wday) const;
    const TimeWindow *next_window(int h, int min, int wday) const;
};
