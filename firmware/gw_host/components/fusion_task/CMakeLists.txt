idf_component_register(
    SRCS "fusion_task.c"
    INCLUDE_DIRS "include"
    REQUIRES common lib_fusion uart_link alarm_out net_mqtt esp_timer freertos log
)
