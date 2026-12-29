cmake_minimum_required(VERSION 3.22)
set(CMAKE_TOOLCHAIN_FILE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/arm-none-eabi.cmake"
    CACHE FILEPATH "Arm bare-metal toolchain")
project(n6-echo LANGUAGES C ASM)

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

add_executable(
  n6-echo.elf
  ${SOURCES} "${IDE}/Application/User/Core/syscalls.c"
  "${IDE}/Application/User/Core/sysmem.c"
  "${IDE}/Application/User/Startup/startup_stm32n657x0hxq_fsbl.s")
target_include_directories(
  n6-echo.elf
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
  n6-echo.elf PRIVATE STM32N657xx USE_HAL_DRIVER NX_INCLUDE_USER_DEFINE_FILE
                      TX_INCLUDE_USER_DEFINE_FILE TX_SINGLE_MODE_SECURE=1)
target_compile_options(n6-echo.elf PRIVATE ${CPU_FLAGS} --specs=nano.specs
                                           -ffunction-sections -fdata-sections)
target_link_options(
  n6-echo.elf PRIVATE ${CPU_FLAGS} --specs=nano.specs "-T${LINKER_SCRIPT}"
  -Wl,--gc-sections,--print-memory-usage,-Map=n6-echo.map)
set_property(
  TARGET n6-echo.elf
  APPEND
  PROPERTY LINK_DEPENDS "${LINKER_SCRIPT}")
add_custom_command(
  TARGET n6-echo.elf
  POST_BUILD
  COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:n6-echo.elf> n6-echo.bin
  BYPRODUCTS n6-echo.bin
  COMMENT "Generating n6-echo.bin for AXISRAM2"
  VERBATIM)
