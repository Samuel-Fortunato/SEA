# "TX falso" para testar o firmware_rx completo com duas placas (ESP-NOW real).
idf_component_register(SRCS "main.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES radio protocol control_types esp_timer esp_wifi esp_hw_support)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu23)
