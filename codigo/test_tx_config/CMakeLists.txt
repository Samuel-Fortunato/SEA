cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../components/control_types"
    "${CMAKE_CURRENT_LIST_DIR}/../components/joystick")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(test_tx_settings)
