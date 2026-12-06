idf_component_register(SRCS "protocol.c" INCLUDE_DIRS "." REQUIRES control_types esp_common)
target_compile_options(${COMPONENT_LIB} PUBLIC -std=gnu23)
