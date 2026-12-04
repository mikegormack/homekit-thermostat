#pragma once

#include <atomic>
#include <functional>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include <bme280.h>
#include <floor_sensor.h>
#include <thermostat.h>

#include "EventLog.h"
#include "FanControl.h"

// Runs the thermostat: samples the sensors, evaluates the schedule/override and reports changes.
// The heating follows the primary sensor. If that has no reading the heating is off, even if the other
// one works: the set point is meant for the sensor that was selected.
// It also runs the fan, if there is one (see set_fan()), with the humidity of the ambient sensor.
// Everything happens in one task; the web pages and the knob only queue requests to it, so they
// never touch NVS or LVGL from their own (small-stack) contexts.
class ThermostatControl
{
public:
    static constexpr int   SAMPLE_MS           = 5000;
    static constexpr int   MAX_SENSOR_FAILURES = 3;      // consecutive, then heating is forced off
    static constexpr float REMOTE_HOURS        = 2.0f;   // how long a set point from HomeKit is kept
    static constexpr float REMOTE_SETPOINT     = 21.0f;  // if it does not say which

    // Stored in NVS and in the event log: do not renumber
    enum class Sensor : uint8_t { AMBIENT = 0, FLOOR = 1 };
    static constexpr int NUM_SENSORS = 2;

    struct Reading
    {
        bool  ok          = false;
        float temperature = 0;
    };

    struct Status
    {
        Thermostat::Status th      = {};
        Sensor             primary = Sensor::AMBIENT;
        Reading            reading[NUM_SENSORS];
        float              humidity = 0;  // measured by the ambient sensor
        float              pressure = 0;
        FanControl::Status fan      = {};

        const Reading &ambient() const { return reading[(int)Sensor::AMBIENT]; }
        const Reading &main() const { return reading[(int)primary]; }
        const Reading &other() const { return reading[1 - (int)primary]; }
    };

    std::function<void(const Status &)> on_update;  // called from the control task

    ThermostatControl(Thermostat &th, EventLog &log);

    void   load();  // selected sensor, mode and frost protection; call once after nvs_flash_init()
    void   set_fan(FanControl *fan) { m_fan = fan; }  // before start()
    void   start(bme280_handle_t ambient, floor_sensor_handle_t floor);  // null: there is no such sensor
    Status status() const;

    // Which sensor the heating follows. Takes effect at the next evaluation (see request_refresh()).
    // set_primary() writes NVS, so not for the LVGL task; false if the choice could not be stored.
    Sensor primary() const { return m_primary; }
    bool   set_primary(LogSrc src, Sensor sensor);

    // The same for the mode and for frost protection while off. A new mode ends an override, also one that
    // was requested before it and is still waiting in the queue.
    bool set_mode(LogSrc src, Thermostat::Mode mode);
    bool set_frost(LogSrc src, bool on);

    // Requests, safe from any task (not from an ISR). Dropped if the queue is full.
    void request_override(LogSrc src, float setpoint, float hours);
    void request_clear(LogSrc src);
    void request_refresh();  // re-evaluate now, e.g. after the schedule or timezone changed

    // From HomeKit, which knows no time limit and no away mode. false: not taken, the queue is full.
    //   OFF        that mode. A set point that comes with it is ignored
    //   SCHEDULE   that mode. A set point that comes with it is stored in the schedule, for all enabled windows
    //   MANUAL     set point for REMOTE_HOURS (at least as long as one that is active), in any mode
    //   SETPOINT   only the set point: as for MANUAL, but nothing happens while off
    //   SCHEDULE_SETPOINT   only the set point: as for SCHEDULE, also while away. But if a manual one has become
    //              active since, or it is off, as for SETPOINT: the schedule is not changed by mistake
    // NAN = no set point. off_setpoint is the one for MANUAL if it was off and none is given.
    enum class Remote : uint8_t { SETPOINT, OFF, MANUAL, SCHEDULE, SCHEDULE_SETPOINT };
    bool request_remote(LogSrc src, Remote mode, float setpoint, float off_setpoint);

    // Away mode on (from the schedule, ending an override) or off (back to the schedule, keeping an override).
    // Does nothing while the mode is off.
    bool request_away(LogSrc src, bool on);

    // The fan mode from HomeKit. false: not taken, the queue is full.
    bool request_fan(LogSrc src, FanControl::Mode mode);

    // Requests are waiting: the status is from before them
    bool busy() const { return m_waiting > 0; }

    // Settings from the knob menu. Apply and store in the control task; the outcome is in save_state().
    // One at a time: a second request while one is pending replaces its outcome.
    enum class SaveState : uint8_t { PENDING, OK, FAILED };
    void      request_window(LogSrc src, int day, int idx, const Thermostat::TimeWindow &w);
    void      request_timezone(LogSrc src, int idx);
    void      request_primary(LogSrc src, Sensor sensor);
    void      request_mode(LogSrc src, Thermostat::Mode mode);
    void      request_frost(LogSrc src, bool on);
    void      request_fan_mode(LogSrc src, FanControl::Mode mode);
    SaveState save_state() const { return m_save_state; }

private:
    enum class Cmd : uint8_t { OVERRIDE, CLEAR, REFRESH, WINDOW, TIMEZONE, PRIMARY, MODE, FROST, REMOTE, AWAY, FAN, FAN_REMOTE };
    struct Request
    {
        Cmd                    cmd;
        LogSrc                 src;
        float                  value  = 0;
        float                  hours  = 0;
        uint8_t                day    = 0;
        uint8_t                idx    = 0;
        Thermostat::TimeWindow window = {};
        uint32_t               order  = 0;  // m_mode_changes when it was made
    };

    Thermostat           &m_th;
    EventLog             &m_log;
    bme280_handle_t       m_ambient = nullptr;
    floor_sensor_handle_t m_floor   = nullptr;
    FanControl           *m_fan     = nullptr;
    QueueHandle_t         m_queue;
    SemaphoreHandle_t     m_mutex;       // guards m_status
    SemaphoreHandle_t     m_save_mutex;  // one change of a stored setting, or of the override, at a time
    Status                m_status;

    std::atomic<SaveState> m_save_state{SaveState::OK};
    std::atomic<Sensor>    m_primary{Sensor::AMBIENT};
    std::atomic<uint32_t>  m_mode_changes{0};  // requested
    std::atomic<int>       m_waiting{0};       // requests in the queue

    int        m_failures[NUM_SENSORS] = {};  // consecutive
    bool       m_fault_logged   = false;  // of the primary sensor

    static void task_entry(void *arg);
    void        run();
    bool        send(const Request &r);
    bool        apply_mode(LogSrc src, Thermostat::Mode mode);
    bool        apply_mode_locked(LogSrc src, Thermostat::Mode mode, bool keep_override);
    void        handle_remote(const Request &r);
    void        store_setpoint(LogSrc src, float setpoint);
    void        handle_away(const Request &r);
    void        send_save(const Request &r);
    void        handle(const Request &r);
    void        sample(Status &st);
    void        record(Status &st, Sensor sensor, bool present, bool ok, float temperature);
    void        check_primary(Status &st);
    void        evaluate(Status &st);
};
