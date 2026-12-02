#pragma once

#include <stddef.h>
#include <stdint.h>
#include <esp_partition.h>
#include <functional>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "ThermostatControl.h"

// Temperatures, humidity and heating every 5 minutes, for the /trends page. Kept for at least 30 days in a flash
// partition of its own, which is written in turn: a power cut costs the last 5 minutes, and a sector is erased
// about once a month. The small NVS partition is left to the settings, Wi-Fi and HomeKit.
class TrendLog
{
public:
    static constexpr int         INTERVAL_S = 300;
    static constexpr const char *PARTITION  = "trend";

    // Stored in flash: do not change
    struct Record
    {
        uint32_t ts;            // start of the interval, unix time
        int16_t  temp[2];       // mean, 0.1 degC, by ThermostatControl::Sensor; NO_TEMP = no reading
        uint8_t  humidity;      // mean, %; NO_HUMIDITY = no reading
        uint8_t  heating;       // % of the time
        uint16_t crc;           // of all the others
    };
    static_assert(sizeof(Record) == 12, "Record must be 12 bytes");
    static constexpr int16_t NO_TEMP     = INT16_MIN;
    static constexpr uint8_t NO_HUMIDITY = 0xFF;

    TrendLog();

    void load();  // call once, before update(); without the partition nothing is recorded

    void update(const ThermostatControl::Status &st);  // from the control task, whenever there is something new
    void clear();

    // The last hours as JSON, oldest first, to be freed by the caller; null if there is no memory.
    //   {"storage":true,"start":ts,"step":seconds,"heating":seconds,"rows":[[ambient,floor,humidity,heating],...]}
    // Every row is the mean of one step, null if nothing was recorded then. No rows until the clock is set.
    // "heating" is how long it was on in all that time.
    char *json(int hours, size_t *len);

    // The same time as CSV, with every single value, in pieces of at most CSV_PIECE bytes. Nothing is locked while a
    // piece is being sent. False if there is no memory (then nothing was sent), or if send() returned false.
    //   Time,Unix time,Ambient (C),Floor (C),Humidity (%),Heating active (%)
    // Empty = no reading. The time is local, of the start of the 5 minutes.
    static constexpr size_t CSV_PIECE = 1024;
    bool csv(int hours, const std::function<bool(const char *text, size_t len)> &send);

    static bool valid_range(int hours) { return step(hours) != 0; }

private:
    struct Header  // of a sector
    {
        uint32_t magic;  // 0 = cleared
        uint32_t seq;    // the newest sector has the highest
        uint32_t check;  // ~seq
        uint32_t unused;
    };
    static constexpr uint32_t MAGIC   = 0x31445254;  // "TRD1"
    static constexpr size_t   SECTOR  = 4096;
    static constexpr int      RECORDS = (SECTOR - sizeof(Header)) / sizeof(Record);  // in a sector

    const esp_partition_t *m_part = nullptr;
    SemaphoreHandle_t      m_mutex;      // guards everything below
    int                    m_sectors = 0;
    int                    m_sector  = -1;       // the one being written
    int                    m_pos     = RECORDS;  // next record in it
    uint32_t               m_seq     = 0;

    // The interval that is being measured
    bool     m_active = false;
    uint32_t m_ts     = 0;
    int64_t  m_last_us;         // last update
    bool     m_heating;         // since then
    int64_t  m_total_us, m_heating_us;
    float    m_sum[3];          // ambient, floor, humidity
    int      m_count[3];

    static int      step(int hours);  // seconds, 0 = there is no such range
    static uint32_t range_start(int hours);  // 0 = the clock is not set

    void begin(uint32_t ts);
    void finish();
    void write(Record r);
    bool open_sector();
    bool read_header(int sector, Header *h) const;
    bool read_sector(int sector, Record *records) const;
    static uint16_t crc(const Record &r);
};
