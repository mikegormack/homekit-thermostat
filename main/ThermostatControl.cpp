#include "ThermostatControl.h"
#include "Timezones.h"

#include <math.h>
#include <esp_log.h>
#include <freertos/task.h>
#include <nvs.h>

static const char *TAG         = "ThermoCtrl";
static const char *NVS_NS      = "thermostat";
static const char *NVS_PRIMARY = "primary";
static const char *NVS_MODE    = "mode";
static const char *NVS_FROST   = "frost";

static uint16_t tenths(float v)
{
    return (uint16_t)(int16_t)lroundf(v * 10.0f);
}

ThermostatControl::ThermostatControl(Thermostat &th, EventLog &log)
    : m_th(th), m_log(log), m_queue(xQueueCreate(16, sizeof(Request))), m_mutex(xSemaphoreCreateMutex()),
      m_save_mutex(xSemaphoreCreateMutex())
{
    assert(m_queue && m_mutex && m_save_mutex);
}

void ThermostatControl::load()
{
    int32_t      sensor = (int32_t)Sensor::AMBIENT;
    int32_t      mode   = (int32_t)Thermostat::Mode::SCHEDULE;
    int32_t      frost  = 1;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK)
    {
        nvs_get_i32(h, NVS_PRIMARY, &sensor);
        nvs_get_i32(h, NVS_MODE, &mode);
        nvs_get_i32(h, NVS_FROST, &frost);
        nvs_close(h);
    }
    m_primary = sensor == (int32_t)Sensor::FLOOR ? Sensor::FLOOR : Sensor::AMBIENT;
    if (mode >= 0 && mode < Thermostat::NUM_MODES)
        m_th.set_mode((Thermostat::Mode)mode);
    m_th.set_frost(frost != 0);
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

bool ThermostatControl::set_primary(LogSrc src, Sensor sensor)
{
    xSemaphoreTake(m_save_mutex, portMAX_DELAY);
    m_primary = sensor;
    bool ok   = store(NVS_PRIMARY, (int32_t)sensor);
    xSemaphoreGive(m_save_mutex);

    m_log.add(src, LogEvt::SENSOR_SELECT, (uint16_t)sensor);
    return ok;
}

bool ThermostatControl::apply_mode_locked(LogSrc src, Thermostat::Mode mode, bool keep_override)
{
    m_th.set_mode(mode, keep_override);
    m_log.add(src, LogEvt::MODE_SELECT, (uint16_t)mode);
    return store(NVS_MODE, (int32_t)mode);
}

bool ThermostatControl::apply_mode(LogSrc src, Thermostat::Mode mode)
{
    xSemaphoreTake(m_save_mutex, portMAX_DELAY);
    bool ok = apply_mode_locked(src, mode, false);
    xSemaphoreGive(m_save_mutex);
    return ok;
}

bool ThermostatControl::set_mode(LogSrc src, Thermostat::Mode mode)
{
    m_mode_changes++;
    return apply_mode(src, mode);
}

bool ThermostatControl::set_frost(LogSrc src, bool on)
{
    xSemaphoreTake(m_save_mutex, portMAX_DELAY);
    m_th.set_frost(on);
    bool ok = store(NVS_FROST, on);
    xSemaphoreGive(m_save_mutex);

    m_log.add(src, LogEvt::FROST_SELECT, on);
    return ok;
}

void ThermostatControl::start(bme280_handle_t ambient, floor_sensor_handle_t floor)
{
    m_ambient = ambient;
    m_floor   = floor;
    xTaskCreate(task_entry, "thermostat", 6144, this, 2, nullptr);
}

ThermostatControl::Status ThermostatControl::status() const
{
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    Status st = m_status;
    xSemaphoreGive(m_mutex);
    st.th = m_th.get_status();  // live, so the remaining override time counts down between samples
    if (m_fan)
        st.fan = m_fan->status();  // and the settings are the latest
    return st;
}

bool ThermostatControl::send(const Request &r)
{
    m_waiting++;
    if (xQueueSend(m_queue, &r, 0) == pdTRUE)
        return true;
    m_waiting--;
    ESP_LOGW(TAG, "Request queue full, request dropped");
    return false;
}

void ThermostatControl::send_save(const Request &r)
{
    m_save_state = SaveState::PENDING;
    if (!send(r))
        m_save_state = SaveState::FAILED;
}

void ThermostatControl::request_window(LogSrc src, int day, int idx, const Thermostat::TimeWindow &w)
{
    Request r = {Cmd::WINDOW, src};
    r.day     = (uint8_t)day;
    r.idx     = (uint8_t)idx;
    r.window  = w;
    send_save(r);
}

void ThermostatControl::request_timezone(LogSrc src, int idx)
{
    Request r = {Cmd::TIMEZONE, src};
    r.idx     = (uint8_t)idx;
    send_save(r);
}

void ThermostatControl::request_primary(LogSrc src, Sensor sensor)
{
    Request r = {Cmd::PRIMARY, src};
    r.idx     = (uint8_t)sensor;
    send_save(r);
}

void ThermostatControl::request_mode(LogSrc src, Thermostat::Mode mode)
{
    Request r = {Cmd::MODE, src};
    r.idx     = (uint8_t)mode;
    m_mode_changes++;
    send_save(r);
}

void ThermostatControl::request_frost(LogSrc src, bool on)
{
    Request r = {Cmd::FROST, src};
    r.idx     = on;
    send_save(r);
}

void ThermostatControl::request_fan_mode(LogSrc src, FanControl::Mode mode)
{
    Request r = {Cmd::FAN, src};
    r.idx     = (uint8_t)mode;
    send_save(r);
}

bool ThermostatControl::request_fan(LogSrc src, FanControl::Mode mode)
{
    Request r = {Cmd::FAN_REMOTE, src};
    r.idx     = (uint8_t)mode;
    return send(r);
}

void ThermostatControl::request_override(LogSrc src, float setpoint, float hours)
{
    Request r = {Cmd::OVERRIDE, src, setpoint, hours};
    r.order   = m_mode_changes;
    send(r);
}

bool ThermostatControl::request_remote(LogSrc src, Remote mode, float setpoint, float off_setpoint)
{
    Request r = {Cmd::REMOTE, src, setpoint, off_setpoint};
    r.idx     = (uint8_t)mode;
    r.order   = m_mode_changes;
    return send(r);
}

bool ThermostatControl::request_away(LogSrc src, bool on)
{
    Request r = {Cmd::AWAY, src};
    r.idx     = on;
    r.order   = m_mode_changes;
    return send(r);
}

void ThermostatControl::request_clear(LogSrc src)
{
    send({Cmd::CLEAR, src, 0, 0});
}

void ThermostatControl::request_refresh()
{
    send({Cmd::REFRESH, LogSrc::SYSTEM, 0, 0});
}

void ThermostatControl::task_entry(void *arg)
{
    static_cast<ThermostatControl *>(arg)->run();
}

void ThermostatControl::run()
{
    const TickType_t period = pdMS_TO_TICKS(SAMPLE_MS);
    Status           st;
    TickType_t       last_sample = xTaskGetTickCount() - period;

    while (true)
    {
        TickType_t since = xTaskGetTickCount() - last_sample;
        TickType_t wait  = since >= period ? 0 : period - since;

        Request r;
        if (xQueueReceive(m_queue, &r, wait) == pdTRUE)
        {
            do  // several requests: evaluate once
            {
                handle(r);
                m_waiting--;
            } while (xQueueReceive(m_queue, &r, 0) == pdTRUE);
        }

        if (xTaskGetTickCount() - last_sample >= period)
        {
            last_sample = xTaskGetTickCount();
            sample(st);
        }
        evaluate(st);
    }
}

void ThermostatControl::handle(const Request &r)
{
    switch (r.cmd)
    {
        case Cmd::OVERRIDE:
        {
            // Not if the mode has been changed since, e.g. to off on the web page: that came last.
            xSemaphoreTake(m_save_mutex, portMAX_DELAY);
            bool valid = r.order == m_mode_changes;
            if (valid)
                m_th.set_override(r.value, r.hours);
            xSemaphoreGive(m_save_mutex);
            if (valid)
                m_log.add(r.src, LogEvt::OVERRIDE_SET, tenths(r.value));
            break;
        }

        case Cmd::CLEAR:
            if (m_th.is_override_active())
            {
                m_th.clear_override();
                m_log.add(r.src, LogEvt::OVERRIDE_CLEAR);
            }
            break;

        case Cmd::REFRESH:
            break;

        case Cmd::WINDOW:
        {
            m_th.set_window((Thermostat::DayType)r.day, r.idx, r.window);
            bool ok = m_th.save() == ESP_OK;
            m_log.add(r.src, LogEvt::SCHED_SAVED);
            m_save_state = ok ? SaveState::OK : SaveState::FAILED;
            break;
        }

        case Cmd::TIMEZONE:
        {
            bool ok = timezone_apply(r.idx);
            m_log.add(r.src, LogEvt::TIMEZONE, r.idx);
            m_save_state = ok ? SaveState::OK : SaveState::FAILED;
            break;
        }

        case Cmd::PRIMARY:
            m_save_state = set_primary(r.src, (Sensor)r.idx) ? SaveState::OK : SaveState::FAILED;
            break;

        case Cmd::MODE:
            m_save_state = apply_mode(r.src, (Thermostat::Mode)r.idx) ? SaveState::OK : SaveState::FAILED;
            break;

        case Cmd::FROST:
            m_save_state = set_frost(r.src, r.idx) ? SaveState::OK : SaveState::FAILED;
            break;

        case Cmd::REMOTE:
            handle_remote(r);
            break;

        case Cmd::AWAY:
            handle_away(r);
            break;

        case Cmd::FAN:
            m_save_state = m_fan && m_fan->set_mode(r.src, (FanControl::Mode)r.idx) ? SaveState::OK : SaveState::FAILED;
            break;

        case Cmd::FAN_REMOTE:
            if (m_fan)
                m_fan->set_mode(r.src, (FanControl::Mode)r.idx);
            break;
    }
}

void ThermostatControl::store_setpoint(LogSrc src, float setpoint)
{
    if (!m_th.set_schedule_setpoint(setpoint))
        return;
    m_th.save();
    m_log.add(src, LogEvt::SCHED_SAVED, tenths(setpoint));
}

void ThermostatControl::handle_remote(const Request &r)
{
    const Remote mode = (Remote)r.idx;

    xSemaphoreTake(m_save_mutex, portMAX_DELAY);
    const Thermostat::Status cur = m_th.get_status();
    if (r.order != m_mode_changes)
    {
        // The mode has been changed since, e.g. to off on the web page: that came last.
    }
    else if (mode == Remote::OFF || mode == Remote::SCHEDULE)
    {
        Thermostat::Mode m = mode == Remote::OFF ? Thermostat::Mode::OFF : Thermostat::Mode::SCHEDULE;
        if (cur.mode != m || cur.override_active)
            apply_mode_locked(r.src, m, false);
        if (mode == Remote::SCHEDULE && !isnan(r.value))
            store_setpoint(r.src, r.value);
    }
    else if (mode == Remote::SCHEDULE_SETPOINT && !cur.off && !cur.override_active)
    {
        store_setpoint(r.src, r.value);
    }
    else if (!(mode != Remote::MANUAL && cur.off) && !(mode == Remote::MANUAL && isnan(r.value) && cur.override_active))
    {
        float sp = r.value;
        if (isnan(sp))
        {
            sp = cur.off ? r.hours : cur.away ? cur.schedule_setpoint : cur.setpoint;
            if (isnan(sp))
                sp = REMOTE_SETPOINT;
        }
        float hours = REMOTE_HOURS;
        if (cur.override_active && cur.override_remaining_s > hours * 3600.0f)
            hours = cur.override_remaining_s / 3600.0f;
        m_th.set_override(sp, hours);
        m_log.add(r.src, LogEvt::OVERRIDE_SET, tenths(sp));
    }
    xSemaphoreGive(m_save_mutex);
}

void ThermostatControl::handle_away(const Request &r)
{
    xSemaphoreTake(m_save_mutex, portMAX_DELAY);
    const Thermostat::Status cur = m_th.get_status();
    if (r.order != m_mode_changes || cur.mode == Thermostat::Mode::OFF)
    {
        // Selected since, or off: that takes priority
    }
    else if (r.idx && (cur.mode != Thermostat::Mode::AWAY || cur.override_active))
    {
        apply_mode_locked(r.src, Thermostat::Mode::AWAY, false);
    }
    else if (!r.idx && cur.mode == Thermostat::Mode::AWAY)
    {
        apply_mode_locked(r.src, Thermostat::Mode::SCHEDULE, true);
    }
    xSemaphoreGive(m_save_mutex);
}

void ThermostatControl::record(Status &st, Sensor sensor, bool present, bool ok, float temperature)
{
    Reading &r = st.reading[(int)sensor];
    int     &n = m_failures[(int)sensor];

    if (ok && temperature > -20.0f && temperature < 60.0f)
    {
        n = 0;
        r = {true, temperature};
        return;
    }
    if (n < MAX_SENSOR_FAILURES)
        n++;
    if (!present)
        n = MAX_SENSOR_FAILURES;
    if (n >= MAX_SENSOR_FAILURES)
        r.ok = false;
}

void ThermostatControl::sample(Status &st)
{
    bme280_data_t d  = {};
    bool          ok = m_ambient && bme280_read(m_ambient, &d) == ESP_OK;
    record(st, Sensor::AMBIENT, m_ambient, ok, d.temperature);
    if (ok)
    {
        st.humidity = d.humidity;
        st.pressure = d.pressure;
    }

    float t = 0;
    ok      = m_floor && floor_sensor_read(m_floor, &t) == ESP_OK;
    record(st, Sensor::FLOOR, m_floor, ok, t);
}

// Takes over a new choice of the primary sensor, and logs when that sensor fails or works again.
void ThermostatControl::check_primary(Status &st)
{
    Sensor primary = m_primary;
    if (st.primary != primary)
    {
        st.primary     = primary;
        m_fault_logged = false;
    }

    bool fault = m_failures[(int)primary] >= MAX_SENSOR_FAILURES;
    if (fault && !m_fault_logged)
    {
        m_fault_logged = true;
        ESP_LOGE(TAG, "No usable reading from the %s sensor, heating off",
                 primary == Sensor::FLOOR ? "floor" : "ambient");
        m_log.add(LogSrc::SYSTEM, LogEvt::SENSOR_FAULT, (uint16_t)primary);
    }
    else if (st.main().ok && m_fault_logged)
    {
        m_fault_logged = false;
        m_log.add(LogSrc::SYSTEM, LogEvt::SENSOR_OK, (uint16_t)primary);
    }
}

void ThermostatControl::evaluate(Status &st)
{
    check_primary(st);

    const Thermostat::Status before = st.th;

    bool expired = st.main().ok ? m_th.update(st.main().temperature) : m_th.update_no_sensor();
    st.th        = m_th.get_status();

    if (expired)
        m_log.add(LogSrc::SCHED, LogEvt::OVERRIDE_END);
    if (st.th.heating != before.heating)
        m_log.add(LogSrc::SYSTEM, st.th.heating ? LogEvt::HEAT_ON : LogEvt::HEAT_OFF,
                  st.main().ok ? tenths(st.main().temperature) : EventLog::NO_READING);
    // Schedule transitions only: overrides and modes log their own events, and until the first NTP sync
    // "away" is just the frost protection fallback.
    if (st.th.away != before.away && st.th.time_valid && before.time_valid && !st.th.override_active &&
        !before.override_active && st.th.mode == before.mode)
        m_log.add(LogSrc::SCHED, st.th.away ? LogEvt::MODE_AWAY : LogEvt::MODE_HOME);

    if (m_fan)
    {
        m_fan->update(st.ambient().ok, st.humidity);
        st.fan = m_fan->status();
    }

    xSemaphoreTake(m_mutex, portMAX_DELAY);
    m_status = st;
    xSemaphoreGive(m_mutex);

    if (on_update)
        on_update(st);
}
