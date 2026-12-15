/*
 * CO2 sensor: ESP32-H2 SuperMini + Sensirion SCD40/SCD41, Zigbee router.
 *
 * Endpoint 10 (HA profile, Temperature Sensor device id) with server clusters:
 *   0x0000 Basic, 0x0003 Identify,
 *   0x0402 Temperature Measurement    (int16, 0.01 degC)
 *   0x0405 Relative Humidity          (uint16, 0.01 %RH)
 *   0x040D Carbon Dioxide Measurement (single float, fraction: ppm * 1e-6)
 *
 * Structure follows esp-zigbee-sdk 2.1 examples/home_automation_devices/temperature_sensor.
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "led_strip.h"

#include "esp_zigbee.h"
#include "ezbee/zha.h"

#include "scd4x.h"

static const char *TAG = "co2_sensor";

#define CO2_EP_ID                 10
#define ZB_STORAGE_PARTITION_NAME "nvs"
/* ZCL character strings: first byte is the length */
#define ZB_MANUFACTURER_NAME      "\x07" "ESP-DIY"
#define ZB_MODEL_IDENTIFIER       "\x0C" "CO2-H2-SCD4x"

/* Sensor ranges (SCD4x datasheet: -10..60 degC operating;
 * SCD40 CO2 specified range 400..2000 ppm, raw output range is 0..40000 ppm).
 * Readings outside Min/Max are still reported as measured, not clamped. */
#define TEMP_MIN_CENTI   (-1000)
#define TEMP_MAX_CENTI   (6000)
#define CO2_MIN_FRACTION (400.0f * 1e-6f)
#define CO2_MAX_FRACTION (2000.0f * 1e-6f)

/* ---------- one-shot timer helper (retry commissioning) ---------- */

typedef struct {
    esp_timer_handle_t timer;
    uint8_t            mode;
} retry_ctx_t;

static void retry_cb(void *arg)
{
    retry_ctx_t *ctx = arg;
    esp_timer_delete(ctx->timer);
    esp_zigbee_lock_acquire(portMAX_DELAY);
    (void)ezb_bdb_start_top_level_commissioning(ctx->mode);
    esp_zigbee_lock_release();
    free(ctx);
}

static void schedule_commissioning(uint8_t mode, uint32_t delay_ms)
{
    retry_ctx_t *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) {
        return;
    }
    ctx->mode                    = mode;
    esp_timer_create_args_t args = {.callback = retry_cb, .arg = ctx, .name = "zb_retry"};
    if (esp_timer_create(&args, &ctx->timer) != ESP_OK) {
        free(ctx);
        return;
    }
    if (esp_timer_start_once(ctx->timer, delay_ms * 1000ULL) != ESP_OK) {
        esp_timer_delete(ctx->timer);
        free(ctx);
    }
}

static void status_led_blink(int times);

/* Push pending log output to the PC before a restart. A restart re-enumerates USB, and anything
 * still in the USB-Serial/JTAG driver's buffer would be lost (seen 2026-11-23). */
static void log_flush(void)
{
    fflush(stdout);
    if (usb_serial_jtag_is_driver_installed()) {
        usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(500));
    }
}

/* Last CO2 reading in ppm for the LED task; 0 = no valid reading yet. */
static volatile uint16_t s_last_co2_ppm;

/* ---------- RGB LED: short CO2 blip (green / yellow / red) ---------- */

#if CONFIG_CO2_RGB_LED_GPIO >= 0
static void rgb_led_task(void *arg)
{
    led_strip_handle_t     strip;
    led_strip_config_t     strip_cfg = {
            .strip_gpio_num = CONFIG_CO2_RGB_LED_GPIO,
            .max_leds       = 1,
            .led_model      = LED_MODEL_WS2812,
    };
#if CONFIG_CO2_RGB_LED_USE_SPI
    led_strip_spi_config_t spi_cfg = {
        .clk_src        = SPI_CLK_SRC_DEFAULT,
        .spi_bus        = SPI2_HOST,
        .flags.with_dma = true,
    };
    ESP_LOGI(TAG, "WS2812: SPI backend");
    esp_err_t init_err = led_strip_new_spi_device(&strip_cfg, &spi_cfg, &strip);
#else
    led_strip_rmt_config_t rmt_cfg = {
        .clk_src       = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000,
    };
    ESP_LOGI(TAG, "WS2812: RMT backend");
    esp_err_t init_err = led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &strip);
#endif
    if (init_err != ESP_OK) {
        ESP_LOGE(TAG, "WS2812 on GPIO%d not available: %s", CONFIG_CO2_RGB_LED_GPIO, esp_err_to_name(init_err));
#if CONFIG_CO2_LED_TEST && CONFIG_CO2_STATUS_LED_GPIO >= 0
        /* Test mode: show the failure on the blue LED (3 fast blinks every 2 s) and keep logging it. */
        while (true) {
            ESP_LOGE(TAG, "LED test: led_strip init failed: %s", esp_err_to_name(init_err));
            status_led_blink(3);
            vTaskDelay(pdMS_TO_TICKS(1400));
        }
#endif
        vTaskDelete(NULL);
    }
    led_strip_clear(strip);
    ESP_LOGI(TAG, "WS2812 on GPIO%d ready", CONFIG_CO2_RGB_LED_GPIO);

    const uint8_t b = CONFIG_CO2_LED_BRIGHTNESS;

#if CONFIG_CO2_LED_TEST
    /* Hardware check: toggle every 5 s, cycling R/G/B/W; blue user LED toggles in step as a reference. */
    static const char   *names[] = {"red", "green", "blue", "white"};
    static const uint8_t rgb[][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}};
    bool                 on       = false;
    int                  idx      = 0;
    while (true) {
        on = !on;
        esp_err_t err;
        if (on) {
            err = led_strip_set_pixel(strip, 0, rgb[idx][0] * b, rgb[idx][1] * b, rgb[idx][2] * b);
            if (err == ESP_OK) {
                err = led_strip_refresh(strip);
            }
            ESP_LOGI(TAG, "LED test: RGB %s on (%s)", names[idx], esp_err_to_name(err));
            idx = (idx + 1) % 4;
        } else {
            err = led_strip_clear(strip);
            ESP_LOGI(TAG, "LED test: RGB off (%s)", esp_err_to_name(err));
        }
#if CONFIG_CO2_STATUS_LED_GPIO >= 0
        gpio_set_level(CONFIG_CO2_STATUS_LED_GPIO, on);
#endif
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
#endif

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(CONFIG_CO2_LED_INTERVAL_S * 1000));
        uint16_t ppm = s_last_co2_ppm;
        if (ppm == 0) {
            continue; /* no reading yet: stay dark */
        }
        if (ppm <= CONFIG_CO2_LED_GOOD_MAX_PPM) {
            led_strip_set_pixel(strip, 0, 0, b, 0); /* green */
        } else if (ppm <= CONFIG_CO2_LED_WARN_MAX_PPM) {
            led_strip_set_pixel(strip, 0, b, b * 2 / 3, 0); /* yellow */
        } else {
            led_strip_set_pixel(strip, 0, b, 0, 0); /* red */
        }
        led_strip_refresh(strip);
        vTaskDelay(pdMS_TO_TICKS(CONFIG_CO2_LED_BLIP_MS));
        led_strip_clear(strip);
    }
}
#endif

/* ---------- sensor task ---------- */

static void set_attr(uint16_t cluster, uint16_t attr, void *value)
{
    ezb_zcl_status_t st = ezb_zcl_set_attr_value(CO2_EP_ID, cluster, EZB_ZCL_CLUSTER_SERVER, attr,
                                                 EZB_ZCL_STD_MANUF_CODE, (uint8_t *)value, false);
    if (st != EZB_ZCL_STATUS_SUCCESS) {
        ESP_LOGW(TAG, "set attr 0x%04x/0x%04x failed: ZCL status 0x%02x", cluster, attr, st);
    }
}

static void sensor_task(void *arg)
{
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port                     = -1,
        .sda_io_num                   = CONFIG_CO2_I2C_SDA_GPIO,
        .scl_io_num                   = CONFIG_CO2_I2C_SCL_GPIO,
        .clk_source                   = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt            = 7,
        .flags.enable_internal_pullup = true, /* breakout boards normally carry 10k pull-ups as well */
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus));
    ESP_ERROR_CHECK(scd4x_init(bus, CONFIG_CO2_I2C_FREQ_HZ));

    /* The sensor may still be measuring after an ESP reset without a power cycle. */
    scd4x_stop_periodic_measurement();

    uint64_t serial = 0;
    if (scd4x_get_serial_number(&serial) == ESP_OK) {
        ESP_LOGI(TAG, "SCD4x serial 0x%012" PRIx64, serial);
    } else {
        ESP_LOGE(TAG, "SCD4x not responding on SDA=%d SCL=%d", CONFIG_CO2_I2C_SDA_GPIO, CONFIG_CO2_I2C_SCL_GPIO);
    }
    ESP_ERROR_CHECK_WITHOUT_ABORT(scd4x_set_temperature_offset(CONFIG_CO2_TEMP_OFFSET_CENTI_C));
    ESP_ERROR_CHECK_WITHOUT_ABORT(scd4x_start_periodic_measurement());

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(CONFIG_CO2_POLL_INTERVAL_S * 1000));

        bool           ready = false;
        scd4x_sample_t s;
        if (scd4x_get_data_ready(&ready) != ESP_OK || !ready) {
            continue;
        }
        if (scd4x_read_measurement(&s) != ESP_OK) {
            ESP_LOGW(TAG, "read_measurement failed");
            continue;
        }
        ESP_LOGI(TAG, "CO2 %u ppm, T %.2f C, RH %.2f %%", s.co2_ppm, s.temperature_c, s.humidity_rh);

        int16_t  temp = (int16_t)(s.temperature_c * 100.0f);
        uint16_t rh   = (uint16_t)(s.humidity_rh * 100.0f);
        float    co2  = (float)s.co2_ppm * 1e-6f;
        s_last_co2_ppm = s.co2_ppm;

#if CONFIG_CO2_DIAG_NO_ZIGBEE
        continue;
#endif
        esp_zigbee_lock_acquire(portMAX_DELAY);
        set_attr(EZB_ZCL_CLUSTER_ID_TEMPERATURE_MEASUREMENT, EZB_ZCL_ATTR_TEMPERATURE_MEASUREMENT_MEASURED_VALUE_ID,
                 &temp);
        set_attr(EZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT, EZB_ZCL_ATTR_REL_HUMIDITY_MEASUREMENT_MEASURED_VALUE_ID,
                 &rh);
        set_attr(EZB_ZCL_CLUSTER_ID_CARBON_DIOXIDE_MEASUREMENT,
                 EZB_ZCL_ATTR_CARBON_DIOXIDE_MEASUREMENT_MEASURED_VALUE_ID, &co2);
        esp_zigbee_lock_release();
    }
}

/* ---------- Zigbee ---------- */

#if CONFIG_CO2_ZB_SCAN_DIAG
/* Diagnostics: after every few failed steering attempts, run an active scan and log every beacon heard
 * (PAN, channel, RSSI, permit-join), then resume steering. Shows whether the coordinator is heard at all
 * and whether its network is open for joining. */
#define STEERING_SCAN_EVERY 5

static int s_beacons;

static void scan_cb(ezb_nwk_active_scan_result_t *r, void *ctx)
{
    if (r) {
        s_beacons++;
        ESP_LOGI(TAG, "  beacon: PAN 0x%04hx ext 0x%016llx ch %u from 0x%04hx RSSI %d LQI %u permit_join %d "
                      "router_cap %d profile %u",
                 r->panid, r->extpanid.u64, r->channel_number, r->shortaddr, r->rssi, r->lqa, r->permit_join,
                 r->router_capacity, r->stack_profile);
        return;
    }
    ESP_LOGI(TAG, "Active scan done: %d beacon(s)", s_beacons);
    schedule_commissioning(EZB_BDB_MODE_NETWORK_STEERING, 1000);
}

static void start_scan_cb(void *ctx)
{
    s_beacons                 = 0;
    ezb_nwk_scan_req_t req    = {
           .scan_type     = EZB_NWK_SCAN_TYPE_ACTIVE,
           .scan_duration = 3, /* (2^3 + 1) * 15.36 ms per channel */
           .scan_channels = CONFIG_CO2_ZB_PRIMARY_CHANNEL_MASK,
           .active_scan_cb = scan_cb,
    };
    ESP_LOGI(TAG, "Active scan on mask 0x%08" PRIx32 "...", (uint32_t)CONFIG_CO2_ZB_PRIMARY_CHANNEL_MASK);
    ezb_err_t err = ezb_nwk_scan(&req);
    if (err != EZB_ERR_NONE) {
        ESP_LOGW(TAG, "Active scan not started (%d)", err);
        schedule_commissioning(EZB_BDB_MODE_NETWORK_STEERING, 1000);
    }
}
#endif /* CONFIG_CO2_ZB_SCAN_DIAG */

static bool app_signal_handler(const ezb_app_signal_t *app_signal)
{
    ezb_app_signal_type_t type = ezb_app_signal_get_type(app_signal);

    switch (type) {
    case EZB_ZDO_SIGNAL_SKIP_STARTUP:
        ESP_LOGI(TAG, "Initialize Zigbee stack");
        ezb_bdb_start_top_level_commissioning(EZB_BDB_MODE_INITIALIZATION);
        break;
    case EZB_BDB_SIGNAL_DEVICE_FIRST_START:
    case EZB_BDB_SIGNAL_DEVICE_REBOOT: {
        ezb_bdb_comm_status_t status = *((ezb_bdb_comm_status_t *)ezb_app_signal_get_params(app_signal));
        if (status == EZB_BDB_STATUS_SUCCESS) {
            ESP_LOGI(TAG, "Started (%sfactory-new)", ezb_bdb_is_factory_new() ? "" : "not ");
            if (ezb_bdb_is_factory_new()) {
                ezb_bdb_start_top_level_commissioning(EZB_BDB_MODE_NETWORK_STEERING);
            }
        } else {
            ESP_LOGW(TAG, "%s failed (0x%02x), retrying", ezb_app_signal_to_string(type), status);
            schedule_commissioning(EZB_BDB_MODE_INITIALIZATION, 1000);
        }
    } break;
    case EZB_BDB_SIGNAL_STEERING: {
        ezb_bdb_comm_status_t status = *((ezb_bdb_comm_status_t *)ezb_app_signal_get_params(app_signal));
        if (status == EZB_BDB_STATUS_SUCCESS) {
            ezb_extpanid_t ext;
            ezb_nwk_get_extended_panid(&ext);
            ESP_LOGI(TAG, "Joined PAN 0x%04hx (ext 0x%llx), channel %d, short 0x%04hx", ezb_nwk_get_panid(), ext.u64,
                     ezb_nwk_get_current_channel(), ezb_nwk_get_short_address());
        } else {
            ESP_LOGW(TAG, "Network steering failed (0x%02x), retrying", status);
#if CONFIG_CO2_ZB_SCAN_DIAG
            static int fails;
            if (++fails % STEERING_SCAN_EVERY == 1 &&
                esp_zigbee_task_queue_post(start_scan_cb, NULL) == ESP_OK) {
                break; /* scan_cb restarts steering */
            }
#endif
            schedule_commissioning(EZB_BDB_MODE_NETWORK_STEERING, 1000);
        }
    } break;
    case EZB_ZDO_SIGNAL_LEAVE: {
        const ezb_zdo_signal_leave_params_t *p = ezb_app_signal_get_params(app_signal);
        ESP_LOGI(TAG, "Left network (type 0x%02x)", p->leave_type);
        if (p->leave_type == EZB_ZDO_LEAVE_TYPE_RESET) {
            /* Local reset via button, or removed by the coordinator: wipe and restart into pairing mode. */
            ESP_LOGW(TAG, "Factory reset, restarting into pairing mode");
            log_flush();
            esp_zigbee_factory_reset();
        }
    } break;
    default:
        ESP_LOGI(TAG, "Zigbee signal %s (0x%02x)", ezb_app_signal_to_string(type), type);
        break;
    }
    return true;
}

/* ---------- BOOT button: long press = leave network + factory reset ---------- */

/* Runs in the Zigbee task (posted via the task queue). */
static void reset_cb(void *ctx)
{
    if (ezb_bdb_is_factory_new()) {
        /* Not on a network: nothing to leave, just wipe and restart. */
        ESP_LOGW(TAG, "Not on a network: factory reset, restarting into pairing mode");
        log_flush();
        esp_zigbee_factory_reset();
    }
    /* On a network: send Leave and clear Zigbee data; EZB_ZDO_SIGNAL_LEAVE (type RESET) then restarts. */
    ezb_bdb_reset_via_local_action();
}

static void status_led_blink(int times)
{
#if CONFIG_CO2_STATUS_LED_GPIO >= 0
    for (int i = 0; i < times; i++) {
        gpio_set_level(CONFIG_CO2_STATUS_LED_GPIO, 1);
        vTaskDelay(pdMS_TO_TICKS(100));
        gpio_set_level(CONFIG_CO2_STATUS_LED_GPIO, 0);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
#endif
}

static void button_task(void *arg)
{
    const gpio_config_t btn = {
        .pin_bit_mask = 1ULL << CONFIG_CO2_RESET_BUTTON_GPIO,
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&btn));
#if CONFIG_CO2_STATUS_LED_GPIO >= 0
    const gpio_config_t led = {.pin_bit_mask = 1ULL << CONFIG_CO2_STATUS_LED_GPIO, .mode = GPIO_MODE_OUTPUT};
    ESP_ERROR_CHECK(gpio_config(&led));
    gpio_set_level(CONFIG_CO2_STATUS_LED_GPIO, 0);
#endif

    const uint32_t poll_ms  = 50;
    const uint32_t hold_ms  = CONFIG_CO2_RESET_HOLD_S * 1000;
    uint32_t       held_ms  = 0;
    bool           fired    = false;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(poll_ms));
        if (gpio_get_level(CONFIG_CO2_RESET_BUTTON_GPIO) != 0) { /* released */
            if (held_ms >= 50 && held_ms < 1000) {
                /* Short press: plain software restart (keeps the network). It re-enumerates USB;
                 * tools/usb_log.py then resets over USB again to keep the log working. */
                ESP_LOGW(TAG, "BOOT short press: restarting");
                log_flush();
                esp_restart();
            }
            held_ms = 0;
            fired   = false;
            continue;
        }
        held_ms += poll_ms;
        if (!fired && held_ms >= hold_ms) {
            fired = true;
            ESP_LOGW(TAG, "BOOT held %d s: leaving network and resetting", CONFIG_CO2_RESET_HOLD_S);
            status_led_blink(5);
            if (esp_zigbee_task_queue_post(reset_cb, NULL) != ESP_OK) {
                ESP_LOGE(TAG, "Could not queue the reset");
                fired = false;
            }
        }
    }
}

static void create_device(void)
{
    ezb_af_device_desc_t                dev_desc = ezb_af_create_device_desc();
    ezb_zha_temperature_sensor_config_t cfg      = EZB_ZHA_TEMPERATURE_SENSOR_CONFIG();
    cfg.basic_cfg.power_source                   = EZB_ZCL_BASIC_POWER_SOURCE_DC_SOURCE;
    cfg.temp_meas_cfg.min_measured_value         = TEMP_MIN_CENTI;
    cfg.temp_meas_cfg.max_measured_value         = TEMP_MAX_CENTI;

    ezb_af_ep_desc_t ep = ezb_zha_create_temperature_sensor(CO2_EP_ID, &cfg);

    ezb_zcl_cluster_desc_t basic =
        ezb_af_endpoint_get_cluster_desc(ep, EZB_ZCL_CLUSTER_ID_BASIC, EZB_ZCL_CLUSTER_SERVER);
    ezb_zcl_basic_cluster_desc_add_attr(basic, EZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID, (void *)ZB_MANUFACTURER_NAME);
    ezb_zcl_basic_cluster_desc_add_attr(basic, EZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID, (void *)ZB_MODEL_IDENTIFIER);

    ezb_zcl_rel_humidity_measurement_cluster_server_config_t rh_cfg = {
        .measured_value     = EZB_ZCL_REL_HUMIDITY_MEASUREMENT_MEASURED_VALUE_DEFAULT_VALUE,
        .min_measured_value = 0,
        .max_measured_value = 10000,
    };
    ESP_ERROR_CHECK(ezb_af_endpoint_add_cluster_desc(
        ep, ezb_zcl_rel_humidity_measurement_create_cluster_desc(&rh_cfg, EZB_ZCL_CLUSTER_SERVER)));

    ezb_zcl_carbon_dioxide_measurement_cluster_server_config_t co2_cfg = {
        .measured_value     = EZB_ZCL_CARBON_DIOXIDE_MEASUREMENT_MEASURED_VALUE_DEFAULT_VALUE,
        .min_measured_value = CO2_MIN_FRACTION,
        .max_measured_value = CO2_MAX_FRACTION,
    };
    ESP_ERROR_CHECK(ezb_af_endpoint_add_cluster_desc(
        ep, ezb_zcl_carbon_dioxide_measurement_create_cluster_desc(&co2_cfg, EZB_ZCL_CLUSTER_SERVER)));

    ESP_ERROR_CHECK(ezb_af_device_add_endpoint_desc(dev_desc, ep));
    ESP_ERROR_CHECK(ezb_af_device_desc_register(dev_desc));
}

static void zigbee_task(void *arg)
{
    esp_zigbee_config_t config = {
        .device_config =
            {
                .device_type         = EZB_NWK_DEVICE_TYPE_ROUTER,
                .install_code_policy = false,
                .zczr_config         = {.max_children = 10},
            },
        .platform_config =
            {
                .storage_partition_name = ZB_STORAGE_PARTITION_NAME,
                .radio_config           = {.radio_mode = ESP_ZIGBEE_RADIO_MODE_NATIVE},
            },
    };
    ESP_ERROR_CHECK(esp_zigbee_init(&config));

    ezb_aps_secur_enable_distributed_security(false);
    ESP_ERROR_CHECK(ezb_bdb_set_primary_channel_set(CONFIG_CO2_ZB_PRIMARY_CHANNEL_MASK));
    ESP_ERROR_CHECK(ezb_bdb_set_secondary_channel_set(CONFIG_CO2_ZB_SECONDARY_CHANNEL_MASK));
    ESP_ERROR_CHECK(ezb_app_signal_add_handler(app_signal_handler));

    create_device();

    ESP_ERROR_CHECK(esp_zigbee_start(false));

    int8_t tx_before = 0, tx_after = 0;
    ezb_get_tx_power(&tx_before);
    ezb_set_tx_power(CONFIG_CO2_ZB_TX_POWER_DBM);
    ezb_get_tx_power(&tx_after);
    ESP_LOGI(TAG, "TX power %d dBm (default was %d dBm)", tx_after, tx_before);
    esp_zigbee_launch_mainloop();

    esp_zigbee_deinit();
    vTaskDelete(NULL);
}

#if CONFIG_CO2_USJ_DIAG
/* Diagnostic: raw writes through the USB-Serial/JTAG driver, echo of received bytes, and the
 * driver's host-connected state on the blue LED. */
static void usj_diag_task(void *arg)
{
    uint32_t n = 0;
    char     line[64];
    uint8_t  rx[64];
    while (true) {
        bool conn = usb_serial_jtag_is_connected();
#if CONFIG_CO2_STATUS_LED_GPIO >= 0
        gpio_set_level(CONFIG_CO2_STATUS_LED_GPIO, conn);
#endif
        int len = snprintf(line, sizeof(line), "USJ alive %" PRIu32 " connected=%d\r\n", n++, conn);
        int wr  = usb_serial_jtag_write_bytes(line, len, pdMS_TO_TICKS(50));
        (void)wr;
        int got = usb_serial_jtag_read_bytes(rx, sizeof(rx), pdMS_TO_TICKS(2000));
        if (got > 0) {
            usb_serial_jtag_write_bytes("echo: ", 6, pdMS_TO_TICKS(50));
            usb_serial_jtag_write_bytes(rx, got, pdMS_TO_TICKS(50));
            usb_serial_jtag_write_bytes("\r\n", 2, pdMS_TO_TICKS(50));
        }
    }
}
#endif

void app_main(void)
{
    /* Console via the USB-Serial/JTAG driver (interrupt-driven, buffered) instead of the default
     * direct-FIFO path, which drops all output while the host is not polling (e.g. during the
     * re-enumeration after every reset) and did not recover reliably on this board. */
    usb_serial_jtag_driver_config_t usj_cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    if (usb_serial_jtag_driver_install(&usj_cfg) == ESP_OK) {
        usb_serial_jtag_vfs_use_driver();
    }

    ESP_ERROR_CHECK(nvs_flash_init());
#if !CONFIG_CO2_DIAG_NO_ZIGBEE
    xTaskCreate(zigbee_task, "zigbee_main", 4096, NULL, 5, NULL);
#endif
    xTaskCreate(sensor_task, "scd4x", 4096, NULL, 4, NULL);
    xTaskCreate(button_task, "button", 3072, NULL, 3, NULL);
#if CONFIG_CO2_USJ_DIAG
    xTaskCreate(usj_diag_task, "usj_diag", 3072, NULL, 2, NULL);
#endif
#if CONFIG_CO2_RGB_LED_GPIO >= 0
    xTaskCreate(rgb_led_task, "rgb_led", 3072, NULL, 2, NULL);
#endif
}
