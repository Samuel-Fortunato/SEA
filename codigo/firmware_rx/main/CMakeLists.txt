idf_component_register(SRCS "main.c" "rx_settings.c" "task_actuation.c" "task_diagnostics.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES servo radio protocol control_types nvs_flash esp_timer)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu23)
