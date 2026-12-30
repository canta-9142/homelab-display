cmake_minimum_required(VERSION 3.22)
set(CMAKE_TOOLCHAIN_FILE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/arm-none-eabi.cmake"
    CACHE FILEPATH "Arm bare-metal toolchain")
project(n6 LANGUAGES C ASM)

if(NOT DEFINED ENV{STM32CUBE_N6})
  message(FATAL_ERROR "Load STM32CubeN6 with nix develop path:.#n6")
endif()

set(BOARD "$ENV{STM32CUBE_N6}/Projects/NUCLEO-N657X0-Q")
set(SAMPLE "${BOARD}/Applications/NetXDuo/Nx_TCP_Echo_Server")
set(IDE "${SAMPLE}/STM32CubeIDE/FSBL")
set(LINKER_SCRIPT "${IDE}/STM32N657X0HXQ_AXISRAM2_fsbl.ld")
set(CPU_FLAGS -mcpu=cortex-m55 -mcmse -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard)

# Map the official sample's linked sources to the pinned Nix store paths.
file(STRINGS "${IDE}/.project" SOURCES
     REGEX "<locationURI>.*\\.[cS]</locationURI>")
list(TRANSFORM SOURCES
     REPLACE ".*<locationURI>PARENT-[27]-PROJECT_LOC/(.*)</locationURI>" "\\1")
list(TRANSFORM SOURCES REPLACE "^FSBL/" "${SAMPLE}/FSBL/")
list(TRANSFORM SOURCES REPLACE "^Drivers/BSP/Components/lan8742/"
                               "$ENV{LAN8742}/")
list(TRANSFORM SOURCES REPLACE "^Drivers/STM32N6xx_HAL_Driver/"
                               "$ENV{STM32_HAL_N6}/")
list(TRANSFORM SOURCES REPLACE "^Middlewares/ST/netxduo/" "$ENV{NETXDUO}/")
list(TRANSFORM SOURCES REPLACE "^Middlewares/ST/threadx/" "$ENV{THREADX}/")

set(PROMETHEUS_IPV4
    ""
    CACHE STRING "IPv4 address of Prometheus or the test relay")
if(PROMETHEUS_IPV4 STREQUAL "")
  set(APP n6-echo)
else()
  set(APP n6-gateway)
  set(PROMETHEUS_PORT
      9090
      CACHE STRING "HTTP port")
  set(PROMETHEUS_JOB
      node
      CACHE STRING "Prometheus job label")
  option(DISPLAY_PROXY "Use the fixed node and CI endpoints" OFF)
  if(DISPLAY_PROXY)
    set(DEFAULT_NTP "162.159.200.1")
  endif()
  set(NTP_IPV4 "${DEFAULT_NTP}" CACHE STRING "NTP server IPv4 address (empty disables NTP)")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_custom_command(
    OUTPUT gateway_config.h nodes.path
    COMMAND
      Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/configure_gateway.py"
      "${PROMETHEUS_IPV4}" "${PROMETHEUS_PORT}" "${PROMETHEUS_JOB}"
      "${DISPLAY_PROXY}" "${NTP_IPV4}"
    DEPENDS configure_gateway.py
    COMMENT "Generating Prometheus HTTP request"
    VERBATIM)
  list(FILTER SOURCES EXCLUDE REGEX "/app_netxduo[.]c$")
  list(APPEND SOURCES gateway.c sntp.c gateway_config.h ../../common/snapshot.c
       "$ENV{NETXDUO}/addons/web/nx_web_http_client.c")
  include(metrics.cmake)
  target_compile_options(metrics PRIVATE ${CPU_FLAGS} --specs=nano.specs
                                         -ffunction-sections -fdata-sections)
endif()

add_executable(
  ${APP}.elf
  ${SOURCES} "${IDE}/Application/User/Core/syscalls.c"
  "${IDE}/Application/User/Core/sysmem.c"
  "${IDE}/Application/User/Startup/startup_stm32n657x0hxq_fsbl.s")
if(APP STREQUAL "n6-gateway")
  target_include_directories(${APP}.elf PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
                                                "$ENV{NETXDUO}/addons/web")
  target_link_libraries(${APP}.elf PRIVATE metrics)
endif()
target_include_directories(
  ${APP}.elf
  PRIVATE "${SAMPLE}/FSBL/Core/Inc"
          "${SAMPLE}/FSBL/AZURE_RTOS/App"
          "${SAMPLE}/FSBL/NetXDuo/App"
          "${SAMPLE}/FSBL/NetXDuo/Target"
          "$ENV{STM32CUBE_N6}/Drivers/CMSIS/Include"
          "$ENV{CMSIS_DEVICE_N6}/Include"
          "$ENV{STM32_HAL_N6}/Inc"
          "$ENV{STM32_HAL_N6}/Inc/Legacy"
          "$ENV{LAN8742}"
          "$ENV{NETXDUO}/common/inc"
          "$ENV{NETXDUO}/common/drivers/ethernet"
          "$ENV{NETXDUO}/addons/dhcp"
          "$ENV{NETXDUO}/tsn/inc"
          "$ENV{NETXDUO}/ports/cortex_m55/gnu/inc"
          "$ENV{THREADX}/common/inc"
          "$ENV{THREADX}/ports/cortex_m55/gnu/inc")
target_compile_definitions(
  ${APP}.elf PRIVATE STM32N657xx USE_HAL_DRIVER NX_INCLUDE_USER_DEFINE_FILE
                     TX_INCLUDE_USER_DEFINE_FILE TX_SINGLE_MODE_SECURE=1)
target_compile_options(${APP}.elf PRIVATE ${CPU_FLAGS} --specs=nano.specs
                                          -ffunction-sections -fdata-sections)
target_link_options(
  ${APP}.elf PRIVATE ${CPU_FLAGS} --specs=nano.specs "-T${LINKER_SCRIPT}"
  -Wl,--gc-sections,--print-memory-usage,-Map=${APP}.map)
set_property(
  TARGET ${APP}.elf
  APPEND
  PROPERTY LINK_DEPENDS "${LINKER_SCRIPT}")
add_custom_command(
  TARGET ${APP}.elf
  POST_BUILD
  COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${APP}.elf> ${APP}.bin
  BYPRODUCTS ${APP}.bin
  COMMENT "Generating ${APP}.bin for AXISRAM2"
  VERBATIM)
