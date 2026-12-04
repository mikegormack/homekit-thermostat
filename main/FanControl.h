#pragma once

#include <stdint.h>
#include <functional>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "EventLog.h"

// The fan on the second relay: off, on, or automatic by the humidity of the ambient sensor.
//
// Automatic: when the humidity reaches the limit, the fan runs for the set time and then stops, also if it is
// still that humid. It starts again only after the humidity has fallen HYSTERESIS below the limit and has risen
// to it once more, so that humid weather does not keep it running. A run that has started runs to its end, even
// if the sensor fails or the limit is changed. Selecting automatic while it is humid starts a run at once.
//
// The settings may be changed from any task; update() is called from the control task, which is the only one
// that switches the relay.
class FanControl
{
public:
    // Stored in NVS and in the event log: do not renumber
    enum class Mode : uint8_t { OFF = 0, ON = 1, AUTO = 2 };
    static constexpr int NUM_MODES = 3;

    static constexpr int MIN_LIMIT       = 40;  // % relative humidity
    static constexpr int MAX_LIMIT       = 95;
    static constexpr int DEFAULT_LIMIT   = 70;
    static constexpr int MIN_MINUTES     = 1;
    static constexpr int MAX_MINUTES     = 240;
    static constexpr int DEFAULT_MINUTES = 30;
    static constexpr int HYSTERESIS      = 5;   // % below the limit before it can start again

    struct Status
    {
        Mode     mode        = Mode::OFF;
        bool     running     = false;
        uint32_t remaining_s = 0;  // of an automatic run
        int      limit       = DEFAULT_LIMIT;
        int      minutes     = DEFAULT_MINUTES;
        bool     armed       = true;  // automatic: starts when it reaches the limit (else: after it has fallen)
    };

    explicit FanControl(EventLog &log);

    void load();  // call once after nvs_flash_init()
    void set_output(std::function<void(bool on)> cb) { m_output = cb; }  // before the control task starts

    // Take effect at the next update(). false: not stored (but in use all the same), or out of range.
    bool set_mode(LogSrc src, Mode mode);
    bool set_settings(LogSrc src, int limit, int minutes);
    static bool valid_settings(int limit, int minutes);

    // With the latest reading of the ambient sensor
    void   update(bool humidity_ok, float humidity);
    Status status() const;

private:
    EventLog                 &m_log;
    SemaphoreHandle_t         m_mutex;       // the state: held only for a moment, the menu reads it
    SemaphoreHandle_t         m_save_mutex;  // one change at a time, so that the one stored is the one in use
    std::function<void(bool)> m_output;

    Mode    m_mode      = Mode::OFF;
    int     m_limit     = DEFAULT_LIMIT;
    int     m_minutes   = DEFAULT_MINUTES;
    bool    m_armed     = true;   // a run may start when it reaches the limit
    int64_t m_run_until = 0;      // esp_timer time (us), unaffected by clock changes; 0 = no automatic run
    bool    m_running   = false;  // what the relay was set to

    uint32_t remaining_s(int64_t now) const;
};
