idf_component_register(SRCS "buzzer.c"
                    INCLUDE_DIRS "include"
                    REQUIRES board_config command esp_driver_gpio)
