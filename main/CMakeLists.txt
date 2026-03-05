idf_component_register(SRCS "main.c"
                    INCLUDE_DIRS "."
                    REQUIRES esp_driver_uart
                    esp_wifi esp_event
                    nvs_flash
                    mqtt
                    )
