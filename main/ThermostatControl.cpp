#include "ThermostatControl.h"
#include "Timezones.h"

#include <math.h>
#include <esp_log.h>
#include <freertos/task.h>
#include <nvs.h>

static const char *TAG         = "ThermoCtrl";
static const char *NVS_NS      = "thermostat";
static const char *NVS_PRIMARY = "primary";

static constexpr TickType_t ADJUST_LOG_DELAY = pdMS_TO_TICKS(3000);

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
    int32_t      v = (int32_t)Sensor::AMBIENT;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK)
    {
        nvs_get_i32(h, NVS_PRIMARY, &v);
        nvs_close(h);
    }
    m_primary = v == (int32_t)Sensor::FLOOR ? Sensor::FLOOR : Sensor::AMBIENT;
}

bool ThermostatControl::set_primary(LogSrc src, Sensor sensor)
{
    xSemaphoreTake(m_save_mutex, portMAX_DELAY);
    m_primary       = sensor;
    bool         ok = false;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK)
    {
        ok = nvs_set_i32(h, NVS_PRIMARY, (int32_t)sensor) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
    }
    xSemaphoreGive(m_save_mutex);

    m_log.add(src, LogEvt::SENSOR_SELECT, (uint16_t)sensor);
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
    return st;
}

bool ThermostatControl::send(const Request &r)
{
    if (xQueueSend(m_queue, &r, 0) == pdTRUE)
        return true;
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

void ThermostatControl::request_override(LogSrc src, float setpoint, float hours)
{
    send({Cmd::OVERRIDE, src, setpoint, hours});
}

void ThermostatControl::request_adjust(LogSrc src, float delta)
{
    send({Cmd::ADJUST, src, delta, 0});
}

void ThermostatControl::request_toggle_away(LogSrc src)
{
    send({Cmd::TOGGLE_AWAY, src, 0, 0});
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
        if (m_adjust_pending && wait > pdMS_TO_TICKS(500))
            wait = pdMS_TO_TICKS(500);

        Request r;
        if (xQueueReceive(m_queue, &r, wait) == pdTRUE)
        {
            handle(r);
            while (xQueueReceive(m_queue, &r, 0) == pdTRUE)  // several knob steps: evaluate once
                handle(r);
        }

        if (xTaskGetTickCount() - last_sample >= period)
        {
            last_sample = xTaskGetTickCount();
            sample(st);
        }
        evaluate(st);

        if (m_adjust_pending && xTaskGetTickCount() - m_adjust_tick >= ADJUST_LOG_DELAY)
        {
            m_adjust_pending = false;
            m_log.add(m_adjust_src, LogEvt::OVERRIDE_SET, tenths(st.th.setpoint));
        }
    }
}

void ThermostatControl::handle(const Request &r)
{
    const Thermostat::Status cur = m_th.get_status();

    switch (r.cmd)
    {
        case Cmd::OVERRIDE:
            m_adjust_pending = false;
            m_th.set_override(r.value, r.hours);
            m_log.add(r.src, LogEvt::OVERRIDE_SET, tenths(r.value));
            break;

        case Cmd::ADJUST:
        {
            // Adjusting an override in progress never shortens it.
            float hours = KNOB_OVERRIDE_HOURS;
            if (cur.override_active && cur.override_remaining_s > hours * 3600.0f)
                hours = cur.override_remaining_s / 3600.0f;
            m_th.set_override(cur.setpoint + r.value, hours);
            m_adjust_pending = true;
            m_adjust_src     = r.src;
            m_adjust_tick    = xTaskGetTickCount();
            break;
        }

        case Cmd::TOGGLE_AWAY:
            m_adjust_pending = false;
            if (cur.away)
                m_th.set_override(HOME_SETPOINT, KNOB_OVERRIDE_HOURS);
            else
                m_th.set_override(Thermostat::AWAY_SETPOINT, KNOB_OVERRIDE_HOURS, true);
            m_log.add(r.src, cur.away ? LogEvt::MODE_HOME : LogEvt::MODE_AWAY);
            break;

        case Cmd::CLEAR:
            m_adjust_pending = false;
            if (cur.override_active)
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
    }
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
    // Schedule transitions only: overrides log their own events, and until the first NTP sync
    // "away" is just the frost protection fallback.
    if (st.th.away != before.away && st.th.time_valid && before.time_valid && !st.th.override_active &&
        !before.override_active)
        m_log.add(LogSrc::SCHED, st.th.away ? LogEvt::MODE_AWAY : LogEvt::MODE_HOME);

    xSemaphoreTake(m_mutex, portMAX_DELAY);
    m_status = st;
    xSemaphoreGive(m_mutex);

    if (on_update)
        on_update(st);
}
