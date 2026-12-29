# HAN reader with Matter over Thread (ESP32-C6). Built with ESP-IDF + esp-matter.
cmake_minimum_required(VERSION 3.5)

if(NOT DEFINED ENV{ESP_MATTER_PATH})
    message(FATAL_ERROR "Set ESP_MATTER_PATH to the folder where esp-matter is cloned (run export.sh in esp-matter)")
endif()

# Release version: shown in Home Assistant (Matter software version) and /info.
# Bump by hand for a release; PROJECT_VER_NUMBER must increase for Matter OTA.
# The exact commit of a build is in /info as "git" (written by tools/han-build.sh).
set(PROJECT_VER "0.2.0")
set(PROJECT_VER_NUMBER 2)

set(ESP_MATTER_PATH $ENV{ESP_MATTER_PATH})
set(MATTER_SDK_PATH ${ESP_MATTER_PATH}/connectedhomeip/connectedhomeip)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

set(EXTRA_COMPONENT_DIRS
    "${MATTER_SDK_PATH}/config/esp32/components"
    "${ESP_MATTER_PATH}/components"
    ${extra_components_dirs_append})

project(han-matter)

idf_build_set_property(CXX_COMPILE_OPTIONS "-std=gnu++17;-Os;-DCHIP_HAVE_CONFIG_H;-Wno-overloaded-virtual" APPEND)
idf_build_set_property(C_COMPILE_OPTIONS "-Os" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Wno-format-nonliteral;-Wno-format-security" APPEND)
