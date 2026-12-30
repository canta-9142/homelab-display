cmake_minimum_required(VERSION 3.22)
set(CMAKE_TOOLCHAIN_FILE
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/arm-none-eabi.cmake"
    CACHE FILEPATH "Arm bare-metal toolchain")
project(homelab-display LANGUAGES C ASM)

if(NOT DEFINED ENV{STM32CUBE_U5}
   OR NOT DEFINED ENV{CMSIS_DEVICE_U5}
   OR NOT DEFINED ENV{STM32_HAL_U5})
  message(FATAL_ERROR "Load STM32CubeU5 with nix develop path:.#build")
endif()

set(DK2 "$ENV{STM32CUBE_U5}/Projects/STM32U5G9J-DK2")
set(BOARD "${DK2}/Templates/TrustZoneDisabled")
set(HAL "$ENV{STM32_HAL_U5}")
set(LINKER_SCRIPT "${BOARD}/STM32CubeIDE/STM32U5G9ZJTXQ_FLASH.ld")
set(CPU_FLAGS -mcpu=cortex-m33 -mthumb -mfpu=fpv5-sp-d16 -mfloat-abi=hard)

add_executable(
  u5.elf
  firmware/u5/main.c
  "${HAL}/Src/stm32u5xx_hal.c"
  "${HAL}/Src/stm32u5xx_hal_cortex.c"
  "${HAL}/Src/stm32u5xx_hal_gpio.c"
  "${HAL}/Src/stm32u5xx_hal_rcc.c"
  "${HAL}/Src/stm32u5xx_hal_rcc_ex.c"
  "${HAL}/Src/stm32u5xx_hal_uart.c"
  "${HAL}/Src/stm32u5xx_hal_uart_ex.c"
  "${BOARD}/Src/system_stm32u5xx.c"
  "${BOARD}/STM32CubeIDE/Example/Startup/startup_stm32u5g9zjtxq.s"
  "${BOARD}/STM32CubeIDE/Example/User/syscalls.c"
  "${BOARD}/STM32CubeIDE/Example/User/sysmem.c")
target_include_directories(
  u5.elf SYSTEM
  PRIVATE "${BOARD}/Inc" "${HAL}/Inc"
          "$ENV{STM32CUBE_U5}/Drivers/CMSIS/Include"
          "$ENV{CMSIS_DEVICE_U5}/Include")
target_compile_definitions(u5.elf PRIVATE STM32U5G9xx USE_HAL_DRIVER)
target_compile_options(
  u5.elf PRIVATE ${CPU_FLAGS} --specs=nano.specs -Wall -Wextra
                 -ffunction-sections -fdata-sections)
option(U5_LIVE "Receive N6 snapshots on the DK2 Arduino D0 pin" OFF)
option(U5_DISPLAY "Build the LVGL screen for the DK2" OFF)
if(U5_DISPLAY OR U5_LIVE)
  include(firmware/u5/display.cmake)
endif()
target_link_options(
  u5.elf PRIVATE ${CPU_FLAGS} --specs=nano.specs "-T${LINKER_SCRIPT}"
  -Wl,--gc-sections,--print-memory-usage,-Map=u5.map)
set_property(
  TARGET u5.elf
  APPEND
  PROPERTY LINK_DEPENDS "${LINKER_SCRIPT}")
add_custom_command(
  TARGET u5.elf
  POST_BUILD
  COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:u5.elf> u5.bin
  BYPRODUCTS u5.bin
  COMMENT "Generating u5.bin for internal Flash"
  VERBATIM)
