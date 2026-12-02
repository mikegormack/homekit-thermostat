#include "TrendLog.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <esp_log.h>
#include <esp_timer.h>

static const char *TAG = "TrendLog";

static constexpr uint32_t CLOCK_SET = 1577836800;  // 2020: before that the time is not known yet

TrendLog::TrendLog() : m_mutex(xSemaphoreCreateMutex())
{
    assert(m_mutex);
}

// ---------------------------------------------------------------------------
// Flash: sectors with a header and RECORDS records, written one after the other, round and round
// ---------------------------------------------------------------------------

uint16_t TrendLog::crc(const Record &r)
{
    const uint8_t *p = (const uint8_t *)&r;
    uint16_t       c = 0xFFFF;
    for (size_t i = 0; i < offsetof(Record, crc); i++)
    {
        c ^= p[i];
        for (int bit = 0; bit < 8; bit++)
            c = (c & 1) ? (c >> 1) ^ 0xA001 : c >> 1;
    }
    return c;
}

bool TrendLog::read_header(int sector, Header *h) const
{
    return esp_partition_read(m_part, sector * SECTOR, h, sizeof(*h)) == ESP_OK && h->magic == MAGIC &&
           h->check == ~h->seq;
}

bool TrendLog::read_sector(int sector, Record *records) const
{
    Header h;
    return read_header(sector, &h) &&
           esp_partition_read(m_part, sector * SECTOR + sizeof(h), records, RECORDS * sizeof(Record)) == ESP_OK;
}

void TrendLog::load()
{
    m_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, PARTITION);
    if (!m_part || m_part->size / SECTOR < 2)
    {
        m_part = nullptr;
        ESP_LOGW(TAG, "No \"%s\" partition, trends are not recorded: the partition table has to be flashed too", PARTITION);
        return;
    }

    m_sectors = m_part->size / SECTOR;
    for (int i = 0; i < m_sectors; i++)
    {
        Header h;
        if (read_header(i, &h) && (m_sector < 0 || h.seq > m_seq))
        {
            m_sector = i;
            m_seq    = h.seq;
        }
    }
    if (m_sector < 0)
    {
        ESP_LOGI(TAG, "Nothing recorded yet");
        return;
    }

    // Goes on behind the last record, also behind one that a power cut has left unfinished
    for (m_pos = RECORDS; m_pos > 0; m_pos--)
    {
        Record r, empty;
        memset(&empty, 0xFF, sizeof(empty));
        size_t at = m_sector * SECTOR + sizeof(Header) + (m_pos - 1) * sizeof(Record);
        if (esp_partition_read(m_part, at, &r, sizeof(r)) != ESP_OK || memcmp(&r, &empty, sizeof(r)) != 0)
            break;
    }
    ESP_LOGI(TAG, "Continues in sector %d of %d, record %d", m_sector, m_sectors, m_pos);
}

// The oldest sector becomes the new one. If that fails the next attempt takes the one after it.
bool TrendLog::open_sector()
{
    m_sector       = (m_sector + 1) % m_sectors;
    const Header h = {MAGIC, m_seq + 1, ~(m_seq + 1), 0xFFFFFFFF};
    if (esp_partition_erase_range(m_part, m_sector * SECTOR, SECTOR) != ESP_OK ||
        esp_partition_write(m_part, m_sector * SECTOR, &h, sizeof(h)) != ESP_OK)
        return false;
    m_seq++;
    m_pos = 0;
    return true;
}

void TrendLog::write(Record r)
{
    r.crc = crc(r);
    if (m_pos >= RECORDS && !open_sector())
    {
        ESP_LOGW(TAG, "Sector %d cannot be used", m_sector);
        return;
    }
    size_t at = m_sector * SECTOR + sizeof(Header) + m_pos * sizeof(Record);
    m_pos++;
    if (esp_partition_write(m_part, at, &r, sizeof(r)) != ESP_OK)
        ESP_LOGW(TAG, "Could not write to sector %d", m_sector);
}

// Only marks the sectors: erasing all of them would stop the display for a second.
void TrendLog::clear()
{
    if (!m_part)
        return;
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    for (int i = 0; i < m_sectors; i++)
    {
        Header         h;
        const uint32_t cleared = 0;
        if (read_header(i, &h) && esp_partition_write(m_part, i * SECTOR, &cleared, sizeof(cleared)) != ESP_OK)
            ESP_LOGW(TAG, "Could not clear sector %d", i);
    }
    m_pos    = RECORDS;
    m_active = false;
    xSemaphoreGive(m_mutex);
    ESP_LOGI(TAG, "Trends cleared");
}

// ---------------------------------------------------------------------------
// Measuring
// ---------------------------------------------------------------------------

void TrendLog::begin(uint32_t ts)
{
    m_active   = true;
    m_ts       = ts;
    m_total_us = m_heating_us = 0;
    for (int i = 0; i < 3; i++)
    {
        m_sum[i]   = 0;
        m_count[i] = 0;
    }
}

void TrendLog::finish()
{
    Record r;
    r.ts = m_ts;
    for (int i = 0; i < 2; i++)
        r.temp[i] = m_count[i] ? (int16_t)lroundf(m_sum[i] / m_count[i] * 10.0f) : NO_TEMP;
    r.humidity = m_count[2] ? (uint8_t)lroundf(m_sum[2] / m_count[2]) : NO_HUMIDITY;
    r.heating  = m_total_us > 0 ? (uint8_t)((m_heating_us * 100 + m_total_us / 2) / m_total_us) : 0;
    write(r);
}

void TrendLog::update(const ThermostatControl::Status &st)
{
    if (!m_part)
        return;

    const uint32_t now   = (uint32_t)time(nullptr);
    const int64_t  us    = esp_timer_get_time();
    const uint32_t ts    = now - now % INTERVAL_S;
    const bool     valid = st.th.time_valid && now >= CLOCK_SET;

    xSemaphoreTake(m_mutex, portMAX_DELAY);
    if (m_active)
    {
        m_total_us += us - m_last_us;
        if (m_heating)
            m_heating_us += us - m_last_us;
        if (!valid || ts != m_ts)
        {
            finish();
            m_active = false;
        }
    }
    if (valid)
    {
        if (!m_active)
            begin(ts);
        const ThermostatControl::Reading &a = st.reading[(int)ThermostatControl::Sensor::AMBIENT];
        const ThermostatControl::Reading &f = st.reading[(int)ThermostatControl::Sensor::FLOOR];
        const bool  ok[3]    = {a.ok, f.ok, a.ok};
        const float value[3] = {a.temperature, f.temperature, st.humidity};
        for (int i = 0; i < 3; i++)
            if (ok[i])
            {
                m_sum[i] += value[i];
                m_count[i]++;
            }
        m_last_us = us;
        m_heating = st.th.heating;
    }
    xSemaphoreGive(m_mutex);
}

// ---------------------------------------------------------------------------
// Reading
// ---------------------------------------------------------------------------

// At most 360 rows, which is about what fits on a screen
int TrendLog::step(int hours)
{
    switch (hours)
    {
        case 24:      return INTERVAL_S;
        case 7 * 24:  return 1800;
        case 30 * 24: return 7200;
        default:      return 0;
    }
}

// Ends with the step that the present time is in
uint32_t TrendLog::range_start(int hours)
{
    const uint32_t now = (uint32_t)time(nullptr), step_s = step(hours);
    return now >= CLOCK_SET ? (now / step_s + 1) * step_s - hours * 3600 : 0;
}

char *TrendLog::json(int hours, size_t *len)
{
    struct Bucket
    {
        int32_t  sum[4];  // ambient, floor, humidity, heating
        uint16_t count[4];
    };
    const int step_s = step(hours);
    if (!step_s)
        return nullptr;

    // One block for everything: that is large enough to be taken from PSRAM, internal memory is scarce.
    // A row takes at most 25 characters: [-100.0,-100.0,100,100],
    const int    rows     = hours * 3600 / step_s;
    const size_t text     = (rows * 26 + 128 + 7) & ~(size_t)7;  // aligned for what comes after it
    const size_t buckets  = rows * sizeof(Bucket);
    char        *out      = (char *)malloc(text + buckets + SECTOR);
    if (!out)
        return nullptr;
    Bucket  *b      = (Bucket *)(out + text);
    Record  *record = (Record *)(out + text + buckets);
    memset(b, 0, buckets);

    const uint32_t start = range_start(hours);
    const bool     valid = start != 0;

    uint32_t heating = 0;  // seconds * 100
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    for (int i = 0; m_part && valid && i < m_sectors; i++)
    {
        if (!read_sector(i, record))
            continue;
        for (int k = 0; k < RECORDS; k++)
        {
            const Record &r = record[k];
            if (r.crc != crc(r) || r.ts < start || r.ts >= start + rows * step_s)
                continue;
            Bucket &d = b[(r.ts - start) / step_s];
            for (int t = 0; t < 2; t++)
                if (r.temp[t] != NO_TEMP)
                {
                    d.sum[t] += r.temp[t];
                    d.count[t]++;
                }
            if (r.humidity != NO_HUMIDITY)
            {
                d.sum[2] += r.humidity;
                d.count[2]++;
            }
            d.sum[3] += r.heating;
            d.count[3]++;
            heating += r.heating * INTERVAL_S;
        }
    }
    xSemaphoreGive(m_mutex);

    size_t n = snprintf(out, text, "{\"storage\":%s,\"start\":%lu,\"step\":%d,\"heating\":%lu,\"rows\":[",
                        m_part ? "true" : "false", (unsigned long)start, step_s, (unsigned long)(heating / 100));
    for (int i = 0; valid && i < rows; i++)
    {
        const Bucket &d = b[i];
        if (i)
            out[n++] = ',';
        if (!d.count[3])
        {
            n += snprintf(out + n, text - n, "null");
            continue;
        }
        char v[3][12] = {"null", "null", "null"};
        for (int t = 0; t < 2; t++)
            if (d.count[t])
                snprintf(v[t], sizeof(v[t]), "%.1f", (double)d.sum[t] / d.count[t] / 10);
        if (d.count[2])
            snprintf(v[2], sizeof(v[2]), "%ld", lround((double)d.sum[2] / d.count[2]));
        n += snprintf(out + n, text - n, "[%s,%s,%s,%ld]", v[0], v[1], v[2], lround((double)d.sum[3] / d.count[3]));
    }
    n += snprintf(out + n, text - n, "]}");
    *len = n;
    return out;
}

bool TrendLog::csv(int hours, const std::function<bool(const char *text, size_t len)> &send)
{
    constexpr size_t LINE = 80;  // 2026-12-02 08:25,1796199900,-100.0,-100.0,100,100
    Record *record = (Record *)malloc(SECTOR + CSV_PIECE);
    if (!record)
        return false;
    char *out = (char *)record + SECTOR;

    const uint32_t start = range_start(hours);
    xSemaphoreTake(m_mutex, portMAX_DELAY);
    const int newest = m_sector;  // as it is now: recording may go on to the next one meanwhile
    xSemaphoreGive(m_mutex);

    size_t n  = snprintf(out, CSV_PIECE, "Time,Unix time,Ambient (C),Floor (C),Humidity (%%),Heating active (%%)\r\n");
    bool   ok = true;
    for (int i = 1; start && i <= m_sectors && ok; i++)
    {
        // From the oldest to the newest
        xSemaphoreTake(m_mutex, portMAX_DELAY);
        const bool there = read_sector((newest + i) % m_sectors, record);
        xSemaphoreGive(m_mutex);

        for (int k = 0; there && ok && k < RECORDS; k++)
        {
            const Record &r = record[k];
            if (r.crc != crc(r) || r.ts < start || r.ts >= start + hours * 3600)
                continue;
            if (n + LINE > CSV_PIECE)
            {
                ok = send(out, n);
                n  = 0;
            }
            time_t    ts = (time_t)r.ts;
            struct tm t;
            localtime_r(&ts, &t);
            n += strftime(out + n, LINE, "%Y-%m-%d %H:%M", &t);
            n += snprintf(out + n, LINE / 2, ",%lu", (unsigned long)r.ts);
            for (int s = 0; s < 2; s++)
                n += r.temp[s] != NO_TEMP ? snprintf(out + n, 12, ",%.1f", r.temp[s] / 10.0) : snprintf(out + n, 12, ",");
            n += r.humidity != NO_HUMIDITY ? snprintf(out + n, 8, ",%u", r.humidity) : snprintf(out + n, 8, ",");
            n += snprintf(out + n, 8, ",%u\r\n", r.heating);
        }
    }
    ok = ok && send(out, n);
    free(record);
    return ok;
}
