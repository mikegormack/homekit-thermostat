#pragma once

#include <stdint.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// Who caused an event (stored in Entry::src).
enum class LogSrc : uint8_t {
    WEB     = 0x00,
    KNOB    = 0x01,
    SCHED   = 0x02,
    HOMEKIT = 0x03,
    SYSTEM  = 0xFF,
};

// Boot and crash keep the codes used by the sprinkler firmware.
enum class LogEvt : uint8_t {
    HEAT_ON        = 0x01,  // value = temperature of the primary sensor, 0.1 degC
    HEAT_OFF       = 0x02,  // the same; NO_READING if there is none
    OVERRIDE_SET   = 0x03,  // value = set point, 0.1 degC
    OVERRIDE_CLEAR = 0x04,
    OVERRIDE_END   = 0x05,  // override ran out, back to the mode
    MODE_HOME      = 0x06,  // by the schedule
    MODE_AWAY      = 0x07,
    SCHED_SAVED    = 0x08,  // value = set point of all windows, 0.1 degC, or 0 = changed in another way
    SENSOR_FAULT   = 0x09,  // no usable reading from the primary sensor (value), heating forced off
    BOOT           = 0x0A,  // value = esp_reset_reason_t
    CRASH          = 0x0B,  // value = esp_reset_reason_t
    SENSOR_OK      = 0x0C,  // value = ThermostatControl::Sensor
    TIMEZONE       = 0x0D,  // value = timezone index
    SENSOR_SELECT  = 0x0E,  // primary sensor selected; value = ThermostatControl::Sensor
    MODE_SELECT    = 0x0F,  // value = Thermostat::Mode
    FROST_SELECT   = 0x10,  // frost protection while off; value = 0 or 1
    FAN_ON         = 0x11,  // value = humidity, 0.1 %; NO_READING if there is none
    FAN_OFF        = 0x12,  // the same
    FAN_MODE       = 0x13,  // value = FanControl::Mode
    FAN_SETTINGS   = 0x14,  // value = humidity limit (%) * 256 + run time (minutes)
};

class EventLog
{
public:
    static constexpr int      MAX_ENTRIES = 128;
    static constexpr uint16_t NO_READING  = 0x8000;  // instead of a temperature

    struct Entry {
        uint32_t ts;    // unix timestamp
        uint8_t  type;  // LogEvt cast
        uint8_t  src;   // LogSrc cast
        uint16_t value;
    };
    static_assert(sizeof(Entry) == 8, "Entry must be 8 bytes");

    EventLog();
    ~EventLog();

    void load();  // call once after nvs_flash_init(); safe to call again
    void add(LogSrc src, LogEvt type, uint16_t value = 0);
    void clear();

    int  toJson(char *buf, int len);       // serialize all entries as JSON array; returns bytes written

private:
    struct Store {
        uint8_t head;
        uint8_t count;
        uint8_t _pad[2];
        Entry   entries[MAX_ENTRIES];
    };
    static_assert(MAX_ENTRIES <= UINT8_MAX, "head and count are uint8_t");

    Store             m_store;
    SemaphoreHandle_t m_mutex;

    void save();
};
