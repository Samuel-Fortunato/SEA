idf_component_register(SRCS "main.c" "../../firmware_tx/main/tx_settings.c"
    INCLUDE_DIRS "." "../../firmware_tx/main"
    PRIV_REQUIRES control_types joystick nvs_flash)
# Isolate test data from the real TX settings.
target_compile_definitions(${COMPONENT_LIB} PRIVATE TX_SETTINGS_NVS_NAMESPACE="sea_tx_test")
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu23)
