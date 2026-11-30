idf_component_register(
    SRCS "sensors.c" "gas_ccs811.c"
    INCLUDE_DIRS "include"
    REQUIRES common zb_node esp_driver_i2c esp_adc esp_driver_gpio esp_timer log freertos
)
