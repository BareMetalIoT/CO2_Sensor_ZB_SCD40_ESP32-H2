#include "scd4x.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_check.h"

static const char *TAG = "scd4x";
static i2c_master_dev_handle_t s_dev;

#define I2C_TIMEOUT_MS 100

/* Command codes (SCD4x datasheet, section 3) */
#define CMD_START_PERIODIC_MEASUREMENT 0x21B1
#define CMD_READ_MEASUREMENT           0xEC05
#define CMD_STOP_PERIODIC_MEASUREMENT  0x3F86
#define CMD_SET_TEMPERATURE_OFFSET     0x241D
#define CMD_GET_DATA_READY_STATUS      0xE4B8
#define CMD_GET_SERIAL_NUMBER          0x3682

/* CRC-8, polynomial 0x31, init 0xFF (datasheet 3.12) */
static uint8_t crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

static esp_err_t send_cmd(uint16_t cmd)
{
    uint8_t buf[2] = {cmd >> 8, cmd & 0xFF};
    return i2c_master_transmit(s_dev, buf, sizeof(buf), I2C_TIMEOUT_MS);
}

static esp_err_t send_cmd_arg(uint16_t cmd, uint16_t arg)
{
    uint8_t buf[5] = {cmd >> 8, cmd & 0xFF, arg >> 8, arg & 0xFF, 0};
    buf[4]         = crc8(&buf[2], 2);
    return i2c_master_transmit(s_dev, buf, sizeof(buf), I2C_TIMEOUT_MS);
}

/* Send a command, wait exec_ms, then read n_words 16-bit words with CRC check. */
static esp_err_t read_words(uint16_t cmd, uint32_t exec_ms, uint16_t *words, size_t n_words)
{
    uint8_t rx[9];
    if (n_words * 3 > sizeof(rx)) {
        return ESP_ERR_INVALID_SIZE;
    }
    ESP_RETURN_ON_ERROR(send_cmd(cmd), TAG, "cmd 0x%04x", cmd);
    vTaskDelay(pdMS_TO_TICKS(exec_ms) + 1);
    ESP_RETURN_ON_ERROR(i2c_master_receive(s_dev, rx, n_words * 3, I2C_TIMEOUT_MS), TAG, "read 0x%04x", cmd);
    for (size_t i = 0; i < n_words; i++) {
        const uint8_t *w = &rx[i * 3];
        if (crc8(w, 2) != w[2]) {
            return ESP_ERR_INVALID_CRC;
        }
        words[i] = ((uint16_t)w[0] << 8) | w[1];
    }
    return ESP_OK;
}

esp_err_t scd4x_init(i2c_master_bus_handle_t bus, uint32_t scl_hz)
{
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = SCD4X_I2C_ADDR,
        .scl_speed_hz    = scl_hz,
    };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &cfg, &s_dev), TAG, "add device");
    /* Power-up time is up to 1000 ms (datasheet table 7). */
    vTaskDelay(pdMS_TO_TICKS(1000));
    return ESP_OK;
}

esp_err_t scd4x_stop_periodic_measurement(void)
{
    esp_err_t err = send_cmd(CMD_STOP_PERIODIC_MEASUREMENT);
    vTaskDelay(pdMS_TO_TICKS(500));
    return err;
}

esp_err_t scd4x_start_periodic_measurement(void)
{
    return send_cmd(CMD_START_PERIODIC_MEASUREMENT);
}

esp_err_t scd4x_get_serial_number(uint64_t *serial)
{
    uint16_t w[3];
    ESP_RETURN_ON_ERROR(read_words(CMD_GET_SERIAL_NUMBER, 1, w, 3), TAG, "serial");
    *serial = ((uint64_t)w[0] << 32) | ((uint64_t)w[1] << 16) | w[2];
    return ESP_OK;
}

esp_err_t scd4x_set_temperature_offset(uint16_t centi_c)
{
    /* word = offset_degC * 2^16 / 175 (datasheet 3.6.1) */
    uint16_t word = (uint16_t)(((uint32_t)centi_c * 65536U) / 17500U);
    esp_err_t err = send_cmd_arg(CMD_SET_TEMPERATURE_OFFSET, word);
    vTaskDelay(pdMS_TO_TICKS(1) + 1);
    return err;
}

esp_err_t scd4x_get_data_ready(bool *ready)
{
    uint16_t w;
    ESP_RETURN_ON_ERROR(read_words(CMD_GET_DATA_READY_STATUS, 1, &w, 1), TAG, "data ready");
    *ready = (w & 0x07FF) != 0;
    return ESP_OK;
}

esp_err_t scd4x_read_measurement(scd4x_sample_t *out)
{
    uint16_t w[3];
    ESP_RETURN_ON_ERROR(read_words(CMD_READ_MEASUREMENT, 1, w, 3), TAG, "measurement");
    out->co2_ppm       = w[0];
    out->temperature_c = -45.0f + 175.0f * (float)w[1] / 65535.0f;
    out->humidity_rh   = 100.0f * (float)w[2] / 65535.0f;
    return ESP_OK;
}
