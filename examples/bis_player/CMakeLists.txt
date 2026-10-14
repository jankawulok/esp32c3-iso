cmake_minimum_required(VERSION 3.22)
include(${CMAKE_CURRENT_LIST_DIR}/receiver_defaults.cmake)

cmake_path(CONVERT "$ENV{IDF_PATH}" TO_CMAKE_PATH_LIST ESP_IDF_PATH)
set(C3_CIS_RE_ADF_LIBS_PATH "$ENV{C3_CIS_RE_ADF_LIBS_PATH}")
if(NOT C3_CIS_RE_ADF_LIBS_PATH)
    set(C3_CIS_RE_ADF_LIBS_PATH "${ESP_IDF_PATH}/../esp-adf/components/esp-adf-libs")
endif()
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/c3_cis_re")
if(NOT C3_CIS_RE_NATIVE_PAYLOAD_ONLY AND EXISTS "${C3_CIS_RE_ADF_LIBS_PATH}/esp_audio_codec/CMakeLists.txt")
    list(APPEND EXTRA_COMPONENT_DIRS "${C3_CIS_RE_ADF_LIBS_PATH}/esp_audio_codec")
endif()
list(APPEND sdkconfig_defaults
    "${ESP_IDF_PATH}/components/mbedtls/config/mbedtls_preset_bt.conf")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
# Export to IDF requirement discovery, which runs in a separate CMake process.
idf_build_set_property(C3_CIS_RE_PAYLOAD_ONLY_BUILD "${C3_CIS_RE_NATIVE_PAYLOAD_ONLY}")
project(c3_bis_player)
