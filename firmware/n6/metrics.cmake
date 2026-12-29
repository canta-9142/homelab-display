if(NOT DEFINED ENV{CORE_JSON})
  message(FATAL_ERROR "Enter the Nix development shell to load coreJSON")
endif()
add_library(
  metrics STATIC
  "${CMAKE_CURRENT_LIST_DIR}/../../common/telemetry.c"
  "${CMAKE_CURRENT_LIST_DIR}/prometheus.c" "$ENV{CORE_JSON}/source/core_json.c")
target_include_directories(
  metrics
  PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../../common" "${CMAKE_CURRENT_LIST_DIR}"
  PRIVATE "$ENV{CORE_JSON}/source/include")
target_compile_features(metrics PUBLIC c_std_11)
