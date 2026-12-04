#include "HomeKit.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <esp_app_desc.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <freertos/task.h>
#include <hap_apple_chars.h>
#include <hap_apple_servs.h>
#include <mdns.h>
#include <nvs.h>
#include <qrcodegen.h>

static const char *TAG    = "HomeKit";
static const char *NVS_NS = "homekit";

static HomeKit *s_homekit;  // the SDK's event handler has no argument

// Values of the two mode characteristics
enum { MODE_OFF = 0, MODE_HEAT = 1, MODE_COOL = 2, MODE_AUTO = 3 };
// and of those of the fan
enum { FAN_MANUAL = 0, FAN_AUTO = 1 };
enum { FAN_INACTIVE = 0, FAN_IDLE = 1, FAN_BLOWING = 2 };

static constexpr float MIN_TEMPERATURE  = -20.0f;  // of the sensors, see ThermostatControl::record()
static constexpr float MAX_TEMPERATURE  = 60.0f;
static constexpr float FIRST_SETPOINT   = 21.0f;   // shown if it is off from the start
static constexpr int   QR_VERSION_MIN   = 2;
static constexpr int   QR_VERSION_LIMIT = 3;
static constexpr int   MAX_NOTIFICATIONS = 16;  // characteristics that change at once

// Stored in the Home app until this changes, so count up when services or characteristics do.
static constexpr int32_t DATABASE_VERSION = 2;  // 2: the fan

HomeKit::HomeKit(ThermostatControl &control)
    : m_control(control), m_lock(xSemaphoreCreateMutex()), m_off_setpoint(NAN)
{
    assert(m_lock);
}

void HomeKit::start(bool (*connected)())
{
    s_homekit   = this;
    m_connected = connected;
    if (xTaskCreate(task_entry, "homekit", 6144, this, 1, nullptr) != pdPASS)
        m_state = HOMEKIT_FAILED;
}

void HomeKit::task_entry(void *arg)
{
    static_cast<HomeKit *>(arg)->run();
}

void HomeKit::run()
{
    // Before that the SDK would announce an accessory that still has to be given a network.
    while (!m_connected())
        vTaskDelay(pdMS_TO_TICKS(500));

    m_state = HOMEKIT_STARTING;
    if (begin())
    {
        m_open_wanted   = false;  // from before the start
        m_remove_wanted = false;
        m_state         = HOMEKIT_UNPAIRED;  // or paired, see status()
        m_control.request_refresh();
    }
    else
    {
        ESP_LOGE(TAG, "Could not start");
        m_state = HOMEKIT_FAILED;
    }

    // Task stacks, Wi-Fi and Bluetooth need internal memory, and HomeKit takes a good part of it
    ESP_LOGI(TAG, "Internal memory: %u bytes free, %u in one piece", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    vTaskDelete(nullptr);
}

// The control task carries these out, see update(): a task of its own for that would only wait.
void HomeKit::open_pairing()
{
    m_open_wanted = true;
    m_control.request_refresh();
}

void HomeKit::remove_pairing()
{
    m_remove_wanted = true;
    m_control.request_refresh();
}

void HomeKit::handle_menu()
{
    bool open = m_open_wanted.exchange(false), remove = m_remove_wanted.exchange(false);
    if (m_state != HOMEKIT_UNPAIRED)
        return;  // not started, or being removed already
    if (open && !m_paired)
        hap_pair_setup_re_enable();
    if (remove && m_paired)
    {
        m_state = HOMEKIT_REMOVING;
        if (hap_reset_pairings() != HAP_SUCCESS)  // otherwise it restarts in a few seconds
            m_state = HOMEKIT_UNPAIRED;
    }
}

void HomeKit::status(homekit_status_t *out)
{
    *out       = {};
    out->state = m_state;
    if (out->state != HOMEKIT_UNPAIRED)
        return;
    if (m_paired)
        out->state = HOMEKIT_PAIRED;
    out->qr = m_qr;
    snprintf(out->code, sizeof(out->code), "%s", m_code);
}

// ---------------------------------------------------------------------------
// Setup code
// ---------------------------------------------------------------------------

// Apple does not allow these
static bool code_too_simple(uint32_t code)
{
    return code % 11111111 == 0 || code == 12345678 || code == 87654321;
}

static bool code_valid(const char *s)
{
    if (strlen(s) != 10 || s[3] != '-' || s[6] != '-')
        return false;
    uint32_t code = 0;
    for (int i = 0; i < 10; i++)
    {
        if (i == 3 || i == 6)
            continue;
        if (s[i] < '0' || s[i] > '9')
            return false;
        code = code * 10 + (s[i] - '0');
    }
    return !code_too_simple(code);
}

static bool id_valid(const char *s)
{
    if (strlen(s) != 4)
        return false;
    for (; *s; s++)
        if (!(*s >= '0' && *s <= '9') && !(*s >= 'A' && *s <= 'Z'))
            return false;
    return true;
}

// Every thermostat makes up its own, once. It is neither logged nor on the web page, only on the display.
bool HomeKit::load_setup_code()
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK)
        return false;

    size_t code_len = sizeof(m_code), id_len = sizeof(m_setup_id);
    bool   ok       = nvs_get_str(h, "code", m_code, &code_len) == ESP_OK && code_valid(m_code) &&
              nvs_get_str(h, "id", m_setup_id, &id_len) == ESP_OK && id_valid(m_setup_id);
    if (!ok)
    {
        uint32_t code;
        do
            code = esp_random();
        while (code >= 4200000000u || code_too_simple(code % 100000000));  // all codes equally likely
        code %= 100000000;
        snprintf(m_code, sizeof(m_code), "%03u-%02u-%03u", (unsigned)(code / 100000), (unsigned)(code / 1000 % 100),
                 (unsigned)(code % 1000));

        static const char CHARS[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
        for (int i = 0; i < 4; i++)
            m_setup_id[i] = CHARS[esp_random() % 36];
        m_setup_id[4] = '\0';

        ok = nvs_set_str(h, "code", m_code) == ESP_OK && nvs_set_str(h, "id", m_setup_id) == ESP_OK &&
             nvs_commit(h) == ESP_OK;
    }
    nvs_close(h);
    return ok;
}

void HomeKit::make_qr()
{
    static uint8_t s_qr[qrcodegen_BUFFER_LEN_FOR_VERSION(QR_VERSION_LIMIT)];
    uint8_t        temp[qrcodegen_BUFFER_LEN_FOR_VERSION(QR_VERSION_LIMIT)];

    char *payload = esp_hap_get_setup_payload(m_code, m_setup_id, false, HAP_CID_THERMOSTAT);
    if (payload && qrcodegen_encodeText(payload, temp, s_qr, qrcodegen_Ecc_QUARTILE, QR_VERSION_MIN, QR_VERSION_LIMIT,
                                        qrcodegen_Mask_AUTO, true))
        m_qr = s_qr;
    free(payload);
}

// ---------------------------------------------------------------------------
// Accessory
// ---------------------------------------------------------------------------

// "1.4.2" of "v1.4.2-12-g31b14d5": HomeKit wants numbers
static void firmware_revision(char *out, size_t len)
{
    const char *version = esp_app_get_description()->version;
    unsigned    a = 1, b = 0, c = 0;
    if (*version == 'v')
        version++;
    if (sscanf(version, "%u.%u.%u", &a, &b, &c) < 2)
    {
        a = 1;
        b = c = 0;
    }
    snprintf(out, len, "%u.%u.%u", a, b, c);
}

int HomeKit::identify(hap_acc_t *acc)
{
    ESP_LOGI(TAG, "Identify");
    return HAP_SUCCESS;
}

void HomeKit::event(hap_event_t event, void *data)
{
    if (event == HAP_EVENT_CTRL_PAIRED || event == HAP_EVENT_CTRL_UNPAIRED)
        s_homekit->m_paired = hap_get_paired_controller_count() > 0;
}

// Tells the Home apps that know this thermostat to read the list of services again
static void check_database_version()
{
    int32_t      stored = DATABASE_VERSION;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK)
        return;
    bool known = nvs_get_i32(h, "db", &stored) == ESP_OK;
    if (!known || stored != DATABASE_VERSION)
    {
        // The task that takes this has only just been created: give it time to get ready
        bool ok = !known;
        for (int i = 0; i < 20 && !ok; i++)
        {
            vTaskDelay(pdMS_TO_TICKS(50));
            ok = hap_update_config_number() == HAP_SUCCESS;
        }
        if (ok && nvs_set_i32(h, "db", DATABASE_VERSION) == ESP_OK)
            nvs_commit(h);
    }
    nvs_close(h);
}

bool HomeKit::begin()
{
    if (!load_setup_code())
        return false;
    make_qr();

    hap_cfg_t cfg;
    hap_get_config(&cfg);
    cfg.unique_param          = UNIQUE_NAME;  // the name ends in a part of the MAC address
    cfg.max_event_notif_chars = MAX_NOTIFICATIONS;
    hap_set_config(&cfg);
    if (hap_init(HAP_TRANSPORT_WIFI) != HAP_SUCCESS)
        return false;

    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    static char serial[13], revision[36];
    snprintf(serial, sizeof(serial), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    firmware_revision(revision, sizeof(revision));

    hap_acc_cfg_t acc_cfg    = {};
    acc_cfg.name             = const_cast<char *>("Thermostat");
    acc_cfg.model            = const_cast<char *>("Knob thermostat");
    acc_cfg.manufacturer     = const_cast<char *>("Homemade");
    acc_cfg.serial_num       = serial;
    acc_cfg.fw_rev           = revision;
    acc_cfg.pv               = const_cast<char *>("1.1.0");
    acc_cfg.cid              = HAP_CID_THERMOSTAT;
    acc_cfg.identify_routine = identify;
    hap_acc_t *acc           = hap_acc_create(&acc_cfg);

    hap_serv_t *thermostat = hap_serv_thermostat_create(MODE_OFF, MODE_AUTO, 20.0f, FIRST_SETPOINT, 0);
    hap_serv_t *away       = hap_serv_switch_create(false);
    hap_serv_t *fan        = hap_serv_fan_v2_create(0);
    if (!acc || !thermostat || !away || !fan)
        return false;

    m_current_mode = hap_serv_get_char_by_uuid(thermostat, HAP_CHAR_UUID_CURRENT_HEATING_COOLING_STATE);
    m_target_mode  = hap_serv_get_char_by_uuid(thermostat, HAP_CHAR_UUID_TARGET_HEATING_COOLING_STATE);
    m_temperature  = hap_serv_get_char_by_uuid(thermostat, HAP_CHAR_UUID_CURRENT_TEMPERATURE);
    m_setpoint     = hap_serv_get_char_by_uuid(thermostat, HAP_CHAR_UUID_TARGET_TEMPERATURE);
    m_humidity     = hap_char_current_relative_humidity_create(0.0f);
    m_away         = hap_serv_get_char_by_uuid(away, HAP_CHAR_UUID_ON);
    m_fan_active   = hap_serv_get_char_by_uuid(fan, HAP_CHAR_UUID_ACTIVE);
    m_fan_target   = hap_char_target_fan_state_create(FAN_AUTO);
    m_fan_current  = hap_char_current_fan_state_create(FAN_INACTIVE);
    hap_char_t *units = hap_serv_get_char_by_uuid(thermostat, HAP_CHAR_UUID_TEMPERATURE_DISPLAY_UNITS);
    if (!m_current_mode || !m_target_mode || !m_temperature || !m_setpoint || !m_humidity || !m_away || !units ||
        !m_fan_active || !m_fan_target || !m_fan_current)
        return false;

    static const uint8_t current_modes[] = {MODE_OFF, MODE_HEAT};
    static const uint8_t target_modes[]  = {MODE_OFF, MODE_HEAT, MODE_AUTO};
    hap_char_add_valid_vals(m_current_mode, current_modes, sizeof(current_modes));
    hap_char_add_valid_vals(m_target_mode, target_modes, sizeof(target_modes));
    hap_char_int_set_constraints(m_current_mode, MODE_OFF, MODE_HEAT, 1);
    hap_char_int_set_constraints(units, 0, 0, 1);  // the display only has Celsius
    hap_char_float_set_constraints(m_temperature, MIN_TEMPERATURE, MAX_TEMPERATURE, 0.1f);
    hap_char_float_set_constraints(m_setpoint, Thermostat::MIN_SETPOINT, Thermostat::MAX_SETPOINT, 0.5f);

    bool ok = hap_serv_add_char(thermostat, m_humidity) == HAP_SUCCESS &&
              hap_serv_add_char(thermostat, hap_char_name_create(const_cast<char *>("Thermostat"))) == HAP_SUCCESS &&
              hap_serv_add_char(away, hap_char_name_create(const_cast<char *>("Away"))) == HAP_SUCCESS &&
              hap_serv_add_char(fan, m_fan_target) == HAP_SUCCESS && hap_serv_add_char(fan, m_fan_current) == HAP_SUCCESS &&
              hap_serv_add_char(fan, hap_char_name_create(const_cast<char *>("Fan"))) == HAP_SUCCESS;
    if (!ok)
        return false;

    hap_serv_set_priv(thermostat, this);
    hap_serv_set_priv(away, this);
    hap_serv_set_write_cb(thermostat, write_thermostat);
    hap_serv_set_read_cb(thermostat, read_thermostat);
    hap_serv_set_write_cb(away, write_away);
    hap_serv_set_priv(fan, this);
    hap_serv_set_write_cb(fan, write_fan);
    hap_serv_mark_primary(thermostat);
    hap_acc_add_serv(acc, thermostat);
    hap_acc_add_serv(acc, away);
    hap_acc_add_serv(acc, fan);
    hap_add_accessory(acc);

    hap_set_setup_code(m_code);
    hap_set_setup_id(m_setup_id);
    hap_register_event_handler(event);
    m_paired = hap_get_paired_controller_count() > 0;

    if (hap_start() != HAP_SUCCESS)
        return false;

    // The SDK uses the same name for every device, which would clash with any other one on this network
    char host[24];
    snprintf(host, sizeof(host), "thermostat-%02x%02x%02x", mac[3], mac[4], mac[5]);
    mdns_hostname_set(host);
    check_database_version();

    xSemaphoreTake(m_lock, portMAX_DELAY);
    m_started = true;
    xSemaphoreGive(m_lock);
    ESP_LOGI(TAG, "Started, %s", m_paired ? "paired" : "not paired");
    return true;
}

// ---------------------------------------------------------------------------
// From the thermostat
// ---------------------------------------------------------------------------

static void set_int(hap_char_t *hc, uint32_t v)
{
    hap_val_t val = {};
    val.u         = v;
    hap_char_update_val(hc, &val);
}

static void set_float(hap_char_t *hc, float v)
{
    hap_val_t val = {};
    val.f         = v;
    hap_char_update_val(hc, &val);
}

static float round_tenth(float v)
{
    return roundf(v * 10.0f) / 10.0f;
}

void HomeKit::update(const ThermostatControl::Status &st)
{
    m_temperature_ok = st.main().ok;
    m_humidity_ok    = st.ambient().ok;
    handle_menu();

    xSemaphoreTake(m_lock, portMAX_DELAY);
    // While a request is waiting, the state is from before it. There will be a newer one right after it.
    if (m_started && !m_control.busy())
    {
        if (!st.th.off)
            m_off_setpoint = NAN;

        set_int(m_current_mode, st.th.heating ? MODE_HEAT : MODE_OFF);
        set_int(m_target_mode, st.th.override_active                          ? MODE_HEAT
                               : st.th.mode == Thermostat::Mode::OFF ? MODE_OFF
                                                                              : MODE_AUTO);
        if (!st.th.off)  // the frost protection temperature would make no sense there
        {
            // In Auto it is the one that can be changed there
            bool scheduled = !st.th.override_active && !isnan(st.th.schedule_setpoint);
            set_float(m_setpoint, round_tenth(scheduled ? st.th.schedule_setpoint : st.th.setpoint));
        }
        if (st.main().ok)
            set_float(m_temperature, round_tenth(st.main().temperature));
        if (st.ambient().ok)
            set_float(m_humidity, roundf(fminf(fmaxf(st.humidity, 0.0f), 100.0f)));

        hap_val_t away = {};
        away.b         = st.th.mode == Thermostat::Mode::AWAY;
        hap_char_update_val(m_away, &away);

        const bool fan_on = st.fan.mode != FanControl::Mode::OFF;
        set_int(m_fan_active, fan_on);
        if (fan_on)  // while off, the Home app keeps what is to happen when it is switched on
            set_int(m_fan_target, st.fan.mode == FanControl::Mode::AUTO ? FAN_AUTO : FAN_MANUAL);
        set_int(m_fan_current, st.fan.running ? FAN_BLOWING : fan_on ? FAN_IDLE : FAN_INACTIVE);
    }
    xSemaphoreGive(m_lock);
}

// ---------------------------------------------------------------------------
// From the Home app (in the task of the SDK's web server)
// ---------------------------------------------------------------------------

// Mode and temperature may come together, e.g. from a scene.
int HomeKit::write_thermostat(hap_write_data_t data[], int count, void *priv, void *write_priv)
{
    HomeKit *self = static_cast<HomeKit *>(priv);
    int      ret  = HAP_SUCCESS;
    auto     mode = ThermostatControl::Remote::SETPOINT;
    float    sp   = NAN;

    xSemaphoreTake(self->m_lock, portMAX_DELAY);
    for (int i = 0; i < count; i++)
    {
        hap_write_data_t &w = data[i];
        *w.status           = HAP_STATUS_SUCCESS;
        if (w.hc == self->m_target_mode && w.val.u == MODE_OFF)
            mode = ThermostatControl::Remote::OFF;
        else if (w.hc == self->m_target_mode && w.val.u == MODE_HEAT)
            mode = ThermostatControl::Remote::MANUAL;
        else if (w.hc == self->m_target_mode && w.val.u == MODE_AUTO)
            mode = ThermostatControl::Remote::SCHEDULE;
        else if (w.hc == self->m_setpoint && w.val.f >= Thermostat::MIN_SETPOINT && w.val.f <= Thermostat::MAX_SETPOINT)
            sp = round_tenth(w.val.f);
        else if (hap_char_get_type_uuid(w.hc) &&
                 strcmp(hap_char_get_type_uuid(w.hc), HAP_CHAR_UUID_TEMPERATURE_DISPLAY_UNITS) == 0 && w.val.u == 0)
            continue;
        else
        {
            *w.status = HAP_STATUS_VAL_INVALID;
            ret       = HAP_FAIL;
        }
    }

    bool known = mode != ThermostatControl::Remote::SETPOINT || !isnan(sp);
    if (known)
    {
        // What a temperature means depends on the mode that the Home app shows
        const uint32_t shown = hap_char_get_val(self->m_target_mode)->u;
        const bool     alone = mode == ThermostatControl::Remote::SETPOINT;
        if (alone && shown == MODE_AUTO)
            mode = ThermostatControl::Remote::SCHEDULE_SETPOINT;
        if (!isnan(sp) && (mode == ThermostatControl::Remote::OFF || (alone && shown == MODE_OFF)))
            self->m_off_setpoint = sp;
        if (self->m_control.request_remote(LogSrc::HOMEKIT, mode, sp, self->m_off_setpoint))
        {
            // At once, so that the Home app does not show the old values again. update() corrects what the
            // thermostat did not accept.
            for (int i = 0; i < count; i++)
                if (*data[i].status == HAP_STATUS_SUCCESS)
                    hap_char_update_val(data[i].hc, &data[i].val);
        }
        else
        {
            for (int i = 0; i < count; i++)
                if (*data[i].status == HAP_STATUS_SUCCESS)
                    *data[i].status = HAP_STATUS_RES_BUSY;
            ret = HAP_FAIL;
        }
    }
    xSemaphoreGive(self->m_lock);
    return ret;
}

int HomeKit::write_away(hap_write_data_t data[], int count, void *priv, void *write_priv)
{
    HomeKit *self = static_cast<HomeKit *>(priv);
    int      ret  = HAP_SUCCESS;

    xSemaphoreTake(self->m_lock, portMAX_DELAY);
    for (int i = 0; i < count; i++)
    {
        if (data[i].hc != self->m_away)
            *data[i].status = HAP_STATUS_VAL_INVALID;
        else if (!self->m_control.request_away(LogSrc::HOMEKIT, data[i].val.b))
            *data[i].status = HAP_STATUS_RES_BUSY;
        else
        {
            *data[i].status = HAP_STATUS_SUCCESS;
            hap_char_update_val(data[i].hc, &data[i].val);
            continue;
        }
        ret = HAP_FAIL;
    }
    xSemaphoreGive(self->m_lock);
    return ret;
}

// Active and the target state may come together, e.g. from a scene
int HomeKit::write_fan(hap_write_data_t data[], int count, void *priv, void *write_priv)
{
    HomeKit *self   = static_cast<HomeKit *>(priv);
    int      ret    = HAP_SUCCESS;
    int      active = -1, target = -1;  // written

    xSemaphoreTake(self->m_lock, portMAX_DELAY);
    for (int i = 0; i < count; i++)
    {
        hap_write_data_t &w = data[i];
        *w.status           = HAP_STATUS_SUCCESS;
        if (w.hc == self->m_fan_active && w.val.u <= 1)
            active = (int)w.val.u;
        else if (w.hc == self->m_fan_target && w.val.u <= 1)
            target = (int)w.val.u;
        else
        {
            *w.status = HAP_STATUS_VAL_INVALID;
            ret       = HAP_FAIL;
        }
    }

    // What is not written is what the Home app shows. Only the target state while it is off: kept for when it is
    // switched on, nothing else happens.
    const bool on = active >= 0 ? active : hap_char_get_val(self->m_fan_active)->u;
    const bool automatic = (target >= 0 ? target : (int)hap_char_get_val(self->m_fan_target)->u) == FAN_AUTO;
    bool       taken     = true;
    if (active >= 0 || (target >= 0 && on))
        taken = self->m_control.request_fan(LogSrc::HOMEKIT, !on        ? FanControl::Mode::OFF
                                                             : automatic ? FanControl::Mode::AUTO
                                                                         : FanControl::Mode::ON);

    for (int i = 0; i < count; i++)
    {
        if (*data[i].status != HAP_STATUS_SUCCESS)
            continue;
        if (taken)
            hap_char_update_val(data[i].hc, &data[i].val);  // update() corrects what was not accepted
        else
        {
            *data[i].status = HAP_STATUS_RES_BUSY;
            ret             = HAP_FAIL;
        }
    }
    xSemaphoreGive(self->m_lock);
    return ret;
}

// Otherwise the last reading would stay there for ever after a sensor has failed
int HomeKit::read_thermostat(hap_char_t *hc, hap_status_t *status, void *priv, void *read_priv)
{
    HomeKit *self = static_cast<HomeKit *>(priv);
    if ((hc == self->m_temperature && !self->m_temperature_ok) || (hc == self->m_humidity && !self->m_humidity_ok))
    {
        *status = HAP_STATUS_COMM_ERR;
        return HAP_FAIL;
    }
    *status = HAP_STATUS_SUCCESS;
    return HAP_SUCCESS;
}
