idf_component_register(SRCS "main.c" "tx_settings.c" "task_joystick.c" "task_imu.c" "task_buttons.c" "task_interface.c" "task_transmission.c" "task_diagnostics.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES joystick mpu6050 lcd push_button radio protocol control_types nvs_flash esp_timer)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu23)
