if(NOT DEFINED ENV{LVGL})
  message(FATAL_ERROR "Use nix develop to load LVGL")
endif()
set(LV_BUILD_CONF_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h"
    CACHE FILEPATH "")
set(CONFIG_LV_BUILD_EXAMPLES
    OFF
    CACHE BOOL "")
set(CONFIG_LV_BUILD_DEMOS
    OFF
    CACHE BOOL "")
set(CONFIG_LV_USE_THORVG_INTERNAL
    OFF
    CACHE BOOL "")
add_subdirectory("$ENV{LVGL}" lvgl EXCLUDE_FROM_ALL)
add_library(dashboard STATIC dashboard.c demo.c history.c backlight.c wall_clock.c flip.c ../common/telemetry.c
                             ../common/snapshot.c)
target_include_directories(dashboard PUBLIC . ../common)
target_link_libraries(dashboard PUBLIC lvgl)
target_compile_options(dashboard PRIVATE -Wall -Wextra)
