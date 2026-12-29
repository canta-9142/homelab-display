cmake_minimum_required(VERSION 3.22)
set(CMAKE_TOOLCHAIN_FILE
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/arm-none-eabi.cmake"
    CACHE FILEPATH "Arm bare-metal toolchain")
project(homelab-display LANGUAGES C ASM)

if(NOT DEFINED ENV{STM32CUBE_U5} OR NOT DEFINED ENV{CMSIS_DEVICE_U5})
  message(FATAL_ERROR "Load STM32CubeU5 with nix develop path:.#build")
endif()

set(DK2 "$ENV{STM32CUBE_U5}/Projects/STM32U5G9J-DK2")
set(BOARD "${DK2}/Templates/TrustZoneDisabled")
set(LINKER_SCRIPT "${BOARD}/STM32CubeIDE/STM32U5G9ZJTXQ_FLASH.ld")
set(CPU_FLAGS -mcpu=cortex-m33 -mthumb -mfpu=fpv5-sp-d16 -mfloat-abi=hard)

add_executable(
  u5.elf
  firmware/u5/main.c
  "${BOARD}/Src/system_stm32u5xx.c"
  "${BOARD}/STM32CubeIDE/Example/Startup/startup_stm32u5g9zjtxq.s"
  "${BOARD}/STM32CubeIDE/Example/User/syscalls.c"
  "${BOARD}/STM32CubeIDE/Example/User/sysmem.c")
target_include_directories(
  u5.elf SYSTEM PRIVATE "$ENV{STM32CUBE_U5}/Drivers/CMSIS/Include"
                        "$ENV{CMSIS_DEVICE_U5}/Include")
target_compile_definitions(u5.elf PRIVATE STM32U5G9xx)
target_compile_options(
  u5.elf PRIVATE ${CPU_FLAGS} --specs=nano.specs -Wall -Wextra
                 -ffunction-sections -fdata-sections)
target_link_options(
  u5.elf PRIVATE ${CPU_FLAGS} --specs=nano.specs "-T${LINKER_SCRIPT}"
  -Wl,--gc-sections,--print-memory-usage,-Map=u5.map)
set_property(
  TARGET u5.elf
  APPEND
  PROPERTY LINK_DEPENDS "${LINKER_SCRIPT}")
