if(CONFIG_FLOOR_SENSOR_MOCK)
    set(src "floor_sensor_mock.c")
else()
    set(src "floor_sensor.c")
endif()

idf_component_register(
    SRCS ${src}
    INCLUDE_DIRS "include"
    REQUIRES "driver"
    PRIV_REQUIRES "esp_timer"
)
