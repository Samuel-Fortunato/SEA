cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../components/joystick"
    "${CMAKE_CURRENT_LIST_DIR}/../components/mpu6050"
    "${CMAKE_CURRENT_LIST_DIR}/../components/lcd"
    "${CMAKE_CURRENT_LIST_DIR}/../components/push_button"
    "${CMAKE_CURRENT_LIST_DIR}/../components/radio"
    "${CMAKE_CURRENT_LIST_DIR}/../components/protocol"
    "${CMAKE_CURRENT_LIST_DIR}/../components/control_types")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(firmware_tx)
