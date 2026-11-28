#include "bme280.h"
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bme280";

#define BME280_REG_ID        0xD0
#define BME280_REG_RESET     0xE0
#define BME280_REG_CTRL_HUM  0xF2
#define BME280_REG_CTRL_MEAS 0xF4
#define BME280_REG_CONFIG    0xF5
#define BME280_REG_DATA      0xF7
#define BME280_CHIP_ID       0x60
#define BME280_RESET_VALUE   0xB6

typedef struct {
    uint16_t dig_T1;
    int16_t  dig_T2, dig_T3;
    uint16_t dig_P1;
    int16_t  dig_P2, dig_P3, dig_P4, dig_P5, dig_P6, dig_P7, dig_P8, dig_P9;
    uint8_t  dig_H1, dig_H3;
    int16_t  dig_H2, dig_H4, dig_H5;
    int8_t   dig_H6;
} bme280_calib_t;

struct bme280_dev_t {
    i2c_master_dev_handle_t dev;
    bme280_calib_t calib;
    int32_t t_fine;
};

static esp_err_t read_reg(bme280_handle_t h, uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(h->dev, &reg, 1, buf, len, pdMS_TO_TICKS(100));
}

static esp_err_t write_reg(bme280_handle_t h, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(h->dev, buf, 2, pdMS_TO_TICKS(100));
}

static esp_err_t read_calibration(bme280_handle_t h)
{
    uint8_t buf[26];
    ESP_RETURN_ON_ERROR(read_reg(h, 0x88, buf, 26), TAG, "calib block 1 failed");
    h->calib.dig_T1 = (uint16_t)(buf[1] << 8 | buf[0]);
    h->calib.dig_T2 = (int16_t) (buf[3] << 8 | buf[2]);
    h->calib.dig_T3 = (int16_t) (buf[5] << 8 | buf[4]);
    h->calib.dig_P1 = (uint16_t)(buf[7] << 8 | buf[6]);
    h->calib.dig_P2 = (int16_t) (buf[9]  << 8 | buf[8]);
    h->calib.dig_P3 = (int16_t) (buf[11] << 8 | buf[10]);
    h->calib.dig_P4 = (int16_t) (buf[13] << 8 | buf[12]);
    h->calib.dig_P5 = (int16_t) (buf[15] << 8 | buf[14]);
    h->calib.dig_P6 = (int16_t) (buf[17] << 8 | buf[16]);
    h->calib.dig_P7 = (int16_t) (buf[19] << 8 | buf[18]);
    h->calib.dig_P8 = (int16_t) (buf[21] << 8 | buf[20]);
    h->calib.dig_P9 = (int16_t) (buf[23] << 8 | buf[22]);
    h->calib.dig_H1 = buf[25];

    uint8_t hbuf[7];
    ESP_RETURN_ON_ERROR(read_reg(h, 0xE1, hbuf, 7), TAG, "calib block 2 failed");
    h->calib.dig_H2 = (int16_t) (hbuf[1] << 8 | hbuf[0]);
    h->calib.dig_H3 = hbuf[2];
    h->calib.dig_H4 = (int16_t) ((hbuf[3] << 4) | (hbuf[4] & 0x0F));
    h->calib.dig_H5 = (int16_t) ((hbuf[5] << 4) | (hbuf[4] >> 4));
    h->calib.dig_H6 = (int8_t)   hbuf[6];
    return ESP_OK;
}

// Compensation formulas from BME280 datasheet section 4.2.3
static int32_t compensate_temp(bme280_handle_t h, int32_t adc_T)
{
    int32_t v1 = ((((adc_T >> 3) - ((int32_t)h->calib.dig_T1 << 1))) * (int32_t)h->calib.dig_T2) >> 11;
    int32_t v2 = (((((adc_T >> 4) - (int32_t)h->calib.dig_T1) *
                    ((adc_T >> 4) - (int32_t)h->calib.dig_T1)) >> 12) * (int32_t)h->calib.dig_T3) >> 14;
    h->t_fine = v1 + v2;
    return (h->t_fine * 5 + 128) >> 8;
}

static uint32_t compensate_press(bme280_handle_t h, int32_t adc_P)
{
    int64_t v1 = (int64_t)h->t_fine - 128000;
    int64_t v2 = v1 * v1 * (int64_t)h->calib.dig_P6;
    v2 += (v1 * (int64_t)h->calib.dig_P5) << 17;
    v2 += (int64_t)h->calib.dig_P4 << 35;
    v1  = ((v1 * v1 * (int64_t)h->calib.dig_P3) >> 8) + ((v1 * (int64_t)h->calib.dig_P2) << 12);
    v1  = (((int64_t)1 << 47) + v1) * (int64_t)h->calib.dig_P1 >> 33;
    if (v1 == 0) return 0;
    int64_t p = 1048576 - adc_P;
    p = (((p << 31) - v2) * 3125) / v1;
    v1 = ((int64_t)h->calib.dig_P9 * (p >> 13) * (p >> 13)) >> 25;
    v2 = ((int64_t)h->calib.dig_P8 * p) >> 19;
    return (uint32_t)((p + v1 + v2) >> 8) + ((uint32_t)h->calib.dig_P7 << 4);
}

static uint32_t compensate_hum(bme280_handle_t h, int32_t adc_H)
{
    int32_t v = h->t_fine - 76800;
    v = (((((adc_H << 14) - ((int32_t)h->calib.dig_H4 << 20) - ((int32_t)h->calib.dig_H5 * v)) + 16384) >> 15) *
         (((((((v * (int32_t)h->calib.dig_H6) >> 10) *
              (((v * (int32_t)h->calib.dig_H3) >> 11) + 32768)) >> 10) + 2097152) *
           (int32_t)h->calib.dig_H2 + 8192) >> 14));
    v -= (((((v >> 15) * (v >> 15)) >> 7) * (int32_t)h->calib.dig_H1) >> 4);
    if (v < 0) v = 0;
    if (v > 419430400) v = 419430400;
    return (uint32_t)(v >> 12);
}

esp_err_t bme280_init(const bme280_config_t *config, bme280_handle_t *out_handle)
{
    esp_err_t ret = ESP_OK;
    struct bme280_dev_t *dev = calloc(1, sizeof(struct bme280_dev_t));
    ESP_RETURN_ON_FALSE(dev, ESP_ERR_NO_MEM, TAG, "no memory");

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = config->dev_addr,
        .scl_speed_hz    = 400 * 1000,
    };
    ESP_GOTO_ON_ERROR(i2c_master_bus_add_device(config->bus, &dev_cfg, &dev->dev), err_free, TAG, "add device failed");

    uint8_t chip_id;
    ESP_GOTO_ON_ERROR(read_reg(dev, BME280_REG_ID, &chip_id, 1), err_dev, TAG, "read chip ID failed");
    ESP_GOTO_ON_FALSE(chip_id == BME280_CHIP_ID, ESP_ERR_NOT_FOUND, err_dev, TAG,
                      "unexpected chip ID 0x%02x (want 0x%02x)", chip_id, BME280_CHIP_ID);

    ESP_GOTO_ON_ERROR(write_reg(dev, BME280_REG_RESET, BME280_RESET_VALUE), err_dev, TAG, "reset failed");
    vTaskDelay(pdMS_TO_TICKS(10));

    ESP_GOTO_ON_ERROR(read_calibration(dev), err_dev, TAG, "calibration failed");

    ESP_GOTO_ON_ERROR(write_reg(dev, BME280_REG_CTRL_HUM,  0x01), err_dev, TAG, "ctrl_hum failed");  // humidity x1
    ESP_GOTO_ON_ERROR(write_reg(dev, BME280_REG_CTRL_MEAS, 0x27), err_dev, TAG, "ctrl_meas failed"); // temp x1, press x1, normal mode
    ESP_GOTO_ON_ERROR(write_reg(dev, BME280_REG_CONFIG,    0xA0), err_dev, TAG, "config failed");     // standby 1000ms, filter off

    *out_handle = dev;
    return ESP_OK;

err_dev:
    i2c_master_bus_rm_device(dev->dev);
err_free:
    free(dev);
    return ret;
}

esp_err_t bme280_read(bme280_handle_t handle, bme280_data_t *data)
{
    uint8_t buf[8];
    ESP_RETURN_ON_ERROR(read_reg(handle, BME280_REG_DATA, buf, 8), TAG, "read data failed");

    int32_t adc_P = (int32_t)((buf[0] << 12) | (buf[1] << 4) | (buf[2] >> 4));
    int32_t adc_T = (int32_t)((buf[3] << 12) | (buf[4] << 4) | (buf[5] >> 4));
    int32_t adc_H = (int32_t)((buf[6] << 8)  |  buf[7]);

    int32_t  T = compensate_temp(handle, adc_T);
    uint32_t P = compensate_press(handle, adc_P);
    uint32_t H = compensate_hum(handle, adc_H);

    data->temperature = T / 100.0f;
    data->pressure    = P / 25600.0f;  // Q24.8 Pa -> hPa
    data->humidity    = H / 1024.0f;

    return ESP_OK;
}

esp_err_t bme280_delete(bme280_handle_t handle)
{
    i2c_master_bus_rm_device(handle->dev);
    free(handle);
    return ESP_OK;
}
