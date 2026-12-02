// Section numbers are those of the application manual, revision 1.4
#include "rv3028.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_log.h"

static const char *TAG = "rv3028";

#define ADDR       0x52
#define TIMEOUT_MS 20  // the chip gives up after 950 ms

#define REG_SECONDS  0x00  // minutes, hours, weekday, date, month, year
#define REG_STATUS   0x0E
#define REG_CONTROL1 0x0F
#define REG_CONTROL2 0x10
#define REG_EEADDR   0x25
#define REG_EEDATA   0x26
#define REG_EECMD    0x27
#define REG_BACKUP   0x37  // mirror of the EEPROM

#define STATUS_PORF   0x01  // the supply was lost, the time is wrong
#define STATUS_BSF    0x20  // it has run on the backup supply
#define STATUS_EEBUSY 0x80
#define CONTROL1_EERD 0x08  // no automatic refresh of the mirror
#define CONTROL2_12H  0x02

#define EECMD_FIRST 0x00
#define EECMD_WRITE 0x21
#define EECMD_READ  0x22

// Switchover in direct mode (DSM), which is the one for capacitors (7.3): it uses them down to 1.1 V, level mode
// only to 2.0 V. DSM needs VBACKUP below 3.0 V here (4.2.2), so the trickle charger stays off: the diode of the
// board charges to less than that.
#define BACKUP_OFFSET 0x80  // part of the factory calibration, not ours
#define BACKUP_FEDE   0x10  // always 1
#define BACKUP_BSM    0x0C
#define BACKUP_DSM    0x04

struct rv3028_dev_t {
    i2c_master_dev_handle_t dev;
};

static esp_err_t read_regs(rv3028_handle_t h, uint8_t reg, uint8_t *data, size_t n)
{
    return i2c_master_transmit_receive(h->dev, &reg, 1, data, n, TIMEOUT_MS);
}

static esp_err_t write_reg(rv3028_handle_t h, uint8_t reg, uint8_t value)
{
    const uint8_t buf[2] = {reg, value};
    return i2c_master_transmit(h->dev, buf, sizeof(buf), TIMEOUT_MS);
}

static esp_err_t wait_eeprom(rv3028_handle_t h)
{
    for (int i = 0; i < 20; i++) {
        uint8_t   status;
        esp_err_t ret = read_regs(h, REG_STATUS, &status, 1);
        if (ret != ESP_OK)
            return ret;
        if (!(status & STATUS_EEBUSY))
            return ESP_OK;
        vTaskDelay(pdMS_TO_TICKS(10) + 1);
    }
    return ESP_ERR_TIMEOUT;
}

static esp_err_t eeprom_command(rv3028_handle_t h, uint8_t cmd)
{
    ESP_RETURN_ON_ERROR(write_reg(h, REG_EECMD, EECMD_FIRST), TAG, "EECMD");
    ESP_RETURN_ON_ERROR(write_reg(h, REG_EECMD, cmd), TAG, "EECMD");
    vTaskDelay(pdMS_TO_TICKS(10) + 1);  // at least 10 ms, EEbusy is not set at once (4.6.7)
    return wait_eeprom(h);
}

// Automatic refresh is off and the EEPROM is not busy. Writes only this byte: an update of all of them would also
// rewrite the calibration.
static esp_err_t store_backup(rv3028_handle_t h, uint8_t old, uint8_t value)
{
    // The EEPROM can only be accessed while the switchover is disabled (3.15.6)
    if (old & BACKUP_BSM) {
        ESP_RETURN_ON_ERROR(write_reg(h, REG_BACKUP, old & ~BACKUP_BSM), TAG, "backup off");
    }
    ESP_RETURN_ON_ERROR(write_reg(h, REG_EEADDR, REG_BACKUP), TAG, "EEADDR");
    ESP_RETURN_ON_ERROR(write_reg(h, REG_EEDATA, value), TAG, "EEDATA");
    ESP_RETURN_ON_ERROR(eeprom_command(h, EECMD_WRITE), TAG, "write");

    uint8_t check;
    ESP_RETURN_ON_ERROR(write_reg(h, REG_EEDATA, (uint8_t)~value), TAG, "EEDATA");
    ESP_RETURN_ON_ERROR(eeprom_command(h, EECMD_READ), TAG, "read");
    ESP_RETURN_ON_ERROR(read_regs(h, REG_EEDATA, &check, 1), TAG, "EEDATA");
    if (check != value)
        return ESP_ERR_INVALID_RESPONSE;
    return write_reg(h, REG_BACKUP, value);  // now it takes effect
}

static esp_err_t setup_backup(rv3028_handle_t h)
{
    // Not before the mirror has been loaded after power up (66 ms): the calibration bit would be lost
    ESP_RETURN_ON_ERROR(wait_eeprom(h), TAG, "EEPROM busy");

    uint8_t control1, backup;
    ESP_RETURN_ON_ERROR(read_regs(h, REG_CONTROL1, &control1, 1), TAG, "control 1");
    ESP_RETURN_ON_ERROR(read_regs(h, REG_BACKUP, &backup, 1), TAG, "backup");

    const uint8_t want = (backup & BACKUP_OFFSET) | BACKUP_FEDE | BACKUP_DSM;
    esp_err_t     ret  = ESP_OK;
    if (backup != want) {
        ESP_LOGI(TAG, "Switchover to the backup supply: %02x -> %02x", backup, want);
        ESP_RETURN_ON_ERROR(write_reg(h, REG_CONTROL1, control1 | CONTROL1_EERD), TAG, "EERD");
        ret = wait_eeprom(h);
        if (ret == ESP_OK)
            ret = store_backup(h, backup, want);
    }
    // Also if a reset has interrupted us the last time
    if (backup != want || (control1 & CONTROL1_EERD)) {
        esp_err_t ret2 = write_reg(h, REG_CONTROL1, control1 & ~CONTROL1_EERD);
        if (ret == ESP_OK)
            ret = ret2;
    }
    return ret;
}

esp_err_t rv3028_init(i2c_master_bus_handle_t bus, rv3028_handle_t *out_handle, bool *backup)
{
    struct rv3028_dev_t *h = calloc(1, sizeof(struct rv3028_dev_t));
    ESP_RETURN_ON_FALSE(h, ESP_ERR_NO_MEM, TAG, "no memory");

    const i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = ADDR,
        .scl_speed_hz    = 400 * 1000,
    };
    esp_err_t ret = i2c_master_bus_add_device(bus, &dev_cfg, &h->dev);
    if (ret != ESP_OK) {
        free(h);
        return ret;
    }

    // No answer is not worth an error message here
    esp_log_level_t level = esp_log_level_get("i2c.master");
    esp_log_level_set("i2c.master", ESP_LOG_NONE);
    uint8_t status;
    ret = read_regs(h, REG_STATUS, &status, 1);
    esp_log_level_set("i2c.master", level);
    if (ret != ESP_OK) {
        i2c_master_bus_rm_device(h->dev);
        free(h);
        return ESP_ERR_NOT_FOUND;
    }

    if (status & STATUS_BSF) {
        ESP_LOGI(TAG, "Has run on the backup supply");
        write_reg(h, REG_STATUS, status & ~STATUS_BSF);
    }
    ret     = setup_backup(h);
    *backup = ret == ESP_OK;
    if (ret != ESP_OK)
        ESP_LOGW(TAG, "Could not set up the backup supply (%s)", esp_err_to_name(ret));
    *out_handle = h;
    return ESP_OK;
}

// Days since 1970-01-01, for 2000 to 2099
static int32_t days_of(int year, int month, int day)
{
    static const uint16_t before[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    const int y = year - 2000;
    int32_t   d = 10957 + y * 365 + (y + 3) / 4 + before[month - 1] + day - 1;
    if (month > 2 && y % 4 == 0)
        d++;
    return d;
}

static int days_in_month(int year, int month)
{
    static const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return days[month - 1] + (month == 2 && year % 4 == 0);
}

// -1 = not a number
static int from_bcd(uint8_t v)
{
    return (v & 0x0F) > 9 || (v >> 4) > 9 ? -1 : (v >> 4) * 10 + (v & 0x0F);
}

static uint8_t to_bcd(int v)
{
    return (uint8_t)(v / 10 << 4 | v % 10);
}

esp_err_t rv3028_get_time(rv3028_handle_t handle, time_t *t)
{
    uint8_t status, control2, r[7];
    ESP_RETURN_ON_ERROR(read_regs(handle, REG_STATUS, &status, 1), TAG, "status");
    if (status & STATUS_PORF)
        return ESP_ERR_INVALID_STATE;
    ESP_RETURN_ON_ERROR(read_regs(handle, REG_CONTROL2, &control2, 1), TAG, "control 2");
    if (control2 & CONTROL2_12H)
        return ESP_ERR_INVALID_RESPONSE;

    // In one go: the counters stand still meanwhile (4.5.2)
    ESP_RETURN_ON_ERROR(read_regs(handle, REG_SECONDS, r, sizeof(r)), TAG, "time");
    const int second = from_bcd(r[0]), minute = from_bcd(r[1]), hour = from_bcd(r[2]);
    const int day = from_bcd(r[4]), month = from_bcd(r[5]), yy = from_bcd(r[6]);
    if (second < 0 || second > 59 || minute < 0 || minute > 59 || hour < 0 || hour > 23 || yy < 0 || month < 1 ||
        month > 12 || day < 1 || day > days_in_month(yy, month))
        return ESP_ERR_INVALID_RESPONSE;

    *t = (time_t)days_of(2000 + yy, month, day) * 86400 + hour * 3600 + minute * 60 + second;
    return ESP_OK;
}

esp_err_t rv3028_set_time(rv3028_handle_t handle, time_t t)
{
    struct tm tm;
    gmtime_r(&t, &tm);
    if (tm.tm_year < 100 || tm.tm_year > 199)
        return ESP_ERR_INVALID_ARG;

    uint8_t control2;
    ESP_RETURN_ON_ERROR(read_regs(handle, REG_CONTROL2, &control2, 1), TAG, "control 2");
    if (control2 & CONTROL2_12H) {
        ESP_RETURN_ON_ERROR(write_reg(handle, REG_CONTROL2, control2 & ~CONTROL2_12H), TAG, "control 2");
    }

    const uint8_t buf[8] = {REG_SECONDS,        to_bcd(tm.tm_sec),  to_bcd(tm.tm_min),     to_bcd(tm.tm_hour),
                            (uint8_t)tm.tm_wday, to_bcd(tm.tm_mday), to_bcd(tm.tm_mon + 1), to_bcd(tm.tm_year - 100)};
    ESP_RETURN_ON_ERROR(i2c_master_transmit(handle->dev, buf, sizeof(buf), TIMEOUT_MS), TAG, "time");

    // Only now that the time is right
    uint8_t status;
    ESP_RETURN_ON_ERROR(read_regs(handle, REG_STATUS, &status, 1), TAG, "status");
    if (status & STATUS_PORF)
        return write_reg(handle, REG_STATUS, status & ~STATUS_PORF);
    return ESP_OK;
}

esp_err_t rv3028_delete(rv3028_handle_t handle)
{
    i2c_master_bus_rm_device(handle->dev);
    free(handle);
    return ESP_OK;
}
