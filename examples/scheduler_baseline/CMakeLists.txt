cmake_minimum_required(VERSION 3.22)
option(C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT "Link native installer and test pre-store refusal" OFF)
if(C3_SAMPLE_SCHED_INSTALLER_PREFLIGHT)
    list(APPEND SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults"
        "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.exclusion")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(c3_scheduler_baseline)
