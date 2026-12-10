# Testa a task real do firmware TX.
idf_component_register(SRCS "main.c" "../../firmware_tx/main/task_imu.c"
    INCLUDE_DIRS "." "../../firmware_tx/main"
    PRIV_REQUIRES mpu6050 protocol control_types esp_timer esp_driver_gpio esp_adc)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu23)
