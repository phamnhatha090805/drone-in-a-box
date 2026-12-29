idf_component_register(SRCS "controller.c"
                    INCLUDE_DIRS "include"
                    REQUIRES command current_sense actuator buzzer limit_switch secrets stepper_motor esp_timer nvs_flash)
