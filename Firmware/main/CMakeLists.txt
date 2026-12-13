idf_component_register(
    SRCS
        "main.c"
        "flow_sensor.c"
        "pressure_sensor.c"
        "battery_sensor.c"
        "gpio_button_handler.c"
        "adc_reader.c"
        "bistable_valve_handler.c"
    INCLUDE_DIRS
        "."          # Directory corrente (main/)
        "include"    # Directory main/include/
    REQUIRES   
        hal
        esp_adc
        esp-zigbee-lib
        esp-zboss-lib          
        esp_common
        nvs_flash
        freertos
        driver
)