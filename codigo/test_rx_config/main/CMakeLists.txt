# Compila o rx_settings.c VERDADEIRO do firmware_rx (nao uma copia) com um main de teste.
idf_component_register(SRCS "main.c" "../../firmware_rx/main/rx_settings.c"
    INCLUDE_DIRS "." "../../firmware_rx/main"
    PRIV_REQUIRES control_types nvs_flash)
# Namespace proprio para nao mexer na configuracao real do RX.
target_compile_definitions(${COMPONENT_LIB} PRIVATE RX_SETTINGS_NVS_NAMESPACE="sea_rx_test")
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu23)
