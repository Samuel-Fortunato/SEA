# Compila o task_buttons.c VERDADEIRO do firmware_tx (nao uma copia) com um main de teste.
idf_component_register(SRCS "main.c" "../../firmware_tx/main/task_buttons.c"
    INCLUDE_DIRS "." "../../firmware_tx/main"
    PRIV_REQUIRES push_button protocol control_types esp_adc esp_driver_gpio)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu23)
