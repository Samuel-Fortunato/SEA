idf_component_register(SRCS "push_button.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_driver_gpio
                       PRIV_REQUIRES esp_timer esp_pm)
