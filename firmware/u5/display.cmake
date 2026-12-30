set(BSP "$ENV{DK2_BSP}")
set(CMAKE_CXX_COMPILER arm-none-eabi-g++)
add_compile_options(${CPU_FLAGS} --specs=nano.specs -ffunction-sections
                    -fdata-sections)
add_subdirectory(display)

# The BSP places the RGB565 framebuffer at 0x200C0000. Keep the stack, heap and
# application data in the 768 KiB below it.
file(READ "${LINKER_SCRIPT}" LD_TEXT)
string(REPLACE "LENGTH = 3008K" "LENGTH = 768K" LD_TEXT "${LD_TEXT}")
if(NOT LD_TEXT MATCHES "LENGTH = 768K")
  message(FATAL_ERROR "Unexpected U5 RAM layout")
endif()
set(LINKER_SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/display.ld")
file(WRITE "${LINKER_SCRIPT}" "${LD_TEXT}")

target_compile_definitions(u5.elf PRIVATE U5_DISPLAY HAL_UART_MODULE_ENABLED)
target_link_libraries(u5.elf PRIVATE dashboard m)
target_include_directories(
  u5.elf SYSTEM BEFORE PRIVATE "${DK2}/Examples/BSP/Inc" "${BSP}/Board"
                               "${BSP}/Components/gt911")
target_sources(
  u5.elf
  PRIVATE firmware/u5/panel.c
          "${BSP}/Board/stm32u5g9j_discovery_bus.c"
          "${BSP}/Board/stm32u5g9j_discovery_lcd.c"
          "${BSP}/Board/stm32u5g9j_discovery_ts.c"
          "${BSP}/Components/gt911/gt911.c"
          "${BSP}/Components/gt911/gt911_reg.c")
foreach(
  module IN
  ITEMS dma
        dma2d
        dma_ex
        exti
        i2c
        i2c_ex
        icache
        ltdc
        ltdc_ex
        pwr
        pwr_ex
        tim
        tim_ex)
  target_sources(u5.elf PRIVATE "${HAL}/Src/stm32u5xx_hal_${module}.c")
endforeach()

if(U5_LIVE)
  set(U5_INSTANCE
      ryzen
      CACHE STRING "Prometheus instance accepted over UART")
  string(LENGTH "${U5_INSTANCE}" INSTANCE_LENGTH)
  if(INSTANCE_LENGTH GREATER 64 OR NOT U5_INSTANCE MATCHES "^[a-zA-Z0-9_.:-]+$")
    message(FATAL_ERROR "Invalid U5 instance label")
  endif()
  target_compile_definitions(u5.elf PRIVATE U5_LIVE
                                            U5_INSTANCE="${U5_INSTANCE}")
  target_sources(u5.elf PRIVATE firmware/u5/receiver.c)
endif()
