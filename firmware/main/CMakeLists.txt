idf_component_register(
    SRCS "main.c" "scd4x.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_i2c esp_driver_gpio esp_driver_usb_serial_jtag nvs_flash esp_timer vfs
)
