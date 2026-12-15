/*
 * Minimal Sensirion SCD40/SCD41 driver on top of the ESP-IDF i2c_master API.
 * Command set and conversions from the SCD4x datasheet (I2C address 0x62).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

#define SCD4X_I2C_ADDR 0x62

typedef struct {
    uint16_t co2_ppm;
    float    temperature_c;
    float    humidity_rh;
} scd4x_sample_t;

esp_err_t scd4x_init(i2c_master_bus_handle_t bus, uint32_t scl_hz);
esp_err_t scd4x_stop_periodic_measurement(void);
esp_err_t scd4x_start_periodic_measurement(void);
esp_err_t scd4x_get_serial_number(uint64_t *serial);
esp_err_t scd4x_set_temperature_offset(uint16_t centi_c);
esp_err_t scd4x_get_data_ready(bool *ready);
esp_err_t scd4x_read_measurement(scd4x_sample_t *out);
