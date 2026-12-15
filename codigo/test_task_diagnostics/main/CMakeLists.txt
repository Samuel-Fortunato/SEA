# Compila o task_diagnostics.c VERDADEIRO do firmware_rx (nao uma copia) com um main de teste.
idf_component_register(SRCS "main.c" "../../firmware_rx/main/task_diagnostics.c"
    INCLUDE_DIRS "." "../../firmware_rx/main"
    PRIV_REQUIRES protocol control_types esp_timer)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu23)
