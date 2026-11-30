idf_component_register(
    SRCS "thermostat.cpp"
    INCLUDE_DIRS "include"
    REQUIRES "nvs_flash" "freertos" "esp_timer"
)
