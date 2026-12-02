idf_component_register(SRC_DIRS
                    "."
                    "ui/components"
                    "ui/screens"
                    "ui"
                    INCLUDE_DIRS
                    "."
                    REQUIRES
                    esp_wifi
                    esp_event
                    esp_netif
                    wifi_provisioning
                    nvs_flash
                    lwip
                    qrcodegen
                    espressif__esp_lcd_touch_cst816s
                    bme280
                    floor_sensor
                    rv3028
                    thermostat
                    esp_http_server
                    json
                    app_update
                    esp_app_format
                    esp_timer
                    esp_partition
                    esp_hap_core
                    esp_hap_apple_profiles
                    espressif__mdns)

# WebLog.cpp wraps the panic handler to keep crash details for the /logs and /system pages.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")
