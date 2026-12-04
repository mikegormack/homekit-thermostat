#pragma once

#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <hap.h>

#include "ThermostatControl.h"
#include "homekit_status.h"

// The thermostat in Apple's Home app: a thermostat with humidity, a switch for "away", and the fan.
//
//   Target mode   Off = off, Auto = the schedule, Heat = a manual set point is active
//   Temperature   in Auto: the set point of the schedule, for all windows that are enabled, and permanently. What
//                 is shown is the one of the active window or of the next one, also while away.
//                 In Heat: the manual set point. While off: kept for when Heat is selected
//   Away          the away mode. Does nothing while off
//   Fan           Active off = off. Active on with Manual = on, with Auto = by the humidity. Auto while it is
//                 off is kept for when it is switched on. Shown as blowing while it runs.
//
// What these mean for the heating is decided in ThermostatControl, see there.
class HomeKit
{
public:
    explicit HomeKit(ThermostatControl &control);

    // Starts as soon as connected() is true. Call once.
    void start(bool (*connected)());

    // Call from the control task whenever the state has been evaluated: passes it on to the Home app, and
    // carries out what the menu asked for.
    void update(const ThermostatControl::Status &st);

    // For the menu: these return at once.
    void status(homekit_status_t *out);
    void open_pairing();   // may be found by the Home app again, for 10 minutes. Nothing if it is paired
    void remove_pairing();  // from all Home apps; restarts

private:
    ThermostatControl &m_control;
    bool (*m_connected)() = nullptr;
    SemaphoreHandle_t m_lock;  // so that update() cannot put back what is just being written

    std::atomic<homekit_state_t> m_state{HOMEKIT_NO_WIFI};
    std::atomic<bool>            m_paired{false};
    std::atomic<bool>            m_temperature_ok{false};
    std::atomic<bool>            m_humidity_ok{false};
    std::atomic<bool>            m_open_wanted{false};
    std::atomic<bool>            m_remove_wanted{false};
    float                        m_off_setpoint;  // written while off, NAN = none
    bool                         m_started = false;  // guarded by m_lock

    char           m_code[12]     = "";  // set before m_state becomes UNPAIRED or PAIRED
    char           m_setup_id[5]  = "";
    const uint8_t *m_qr           = nullptr;

    hap_char_t *m_current_mode = nullptr;
    hap_char_t *m_target_mode  = nullptr;
    hap_char_t *m_temperature  = nullptr;
    hap_char_t *m_setpoint     = nullptr;
    hap_char_t *m_humidity     = nullptr;
    hap_char_t *m_away         = nullptr;
    hap_char_t *m_fan_active   = nullptr;
    hap_char_t *m_fan_target   = nullptr;
    hap_char_t *m_fan_current  = nullptr;

    static void task_entry(void *arg);
    void        run();
    bool        load_setup_code();
    void        make_qr();
    bool        begin();
    void        handle_menu();

    static int  identify(hap_acc_t *acc);
    static void event(hap_event_t event, void *data);
    static int  write_thermostat(hap_write_data_t data[], int count, void *priv, void *write_priv);
    static int  write_away(hap_write_data_t data[], int count, void *priv, void *write_priv);
    static int  write_fan(hap_write_data_t data[], int count, void *priv, void *write_priv);
    static int  read_thermostat(hap_char_t *hc, hap_status_t *status, void *priv, void *read_priv);
};
