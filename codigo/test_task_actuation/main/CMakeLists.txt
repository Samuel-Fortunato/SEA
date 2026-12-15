# Compila o task_actuation.c e o rx_settings.c VERDADEIROS do firmware_rx (nao copias)
# com um main de teste que faz de TX e de callback ESP-NOW.
idf_component_register(SRCS "main.c" "../../firmware_rx/main/task_actuation.c"
                            "../../firmware_rx/main/rx_settings.c"
    INCLUDE_DIRS "." "../../firmware_rx/main"
    PRIV_REQUIRES servo protocol control_types nvs_flash esp_timer esp_wifi)
# Namespace NVS proprio para nao mexer na configuracao real do RX.
target_compile_definitions(${COMPONENT_LIB} PRIVATE RX_SETTINGS_NVS_NAMESPACE="sea_rx_acttest")
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu23)
# Sem Wi-Fi neste teste: as chamadas a esp_now_send() do task_actuation.c passam a
# chamar __wrap_esp_now_send() (definida no main.c), que guarda a resposta.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_now_send")
