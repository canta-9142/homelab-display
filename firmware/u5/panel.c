#include "panel.h"
#include "dashboard.h"
#include "stm32u5g9j_discovery_lcd.h"
#include "stm32u5g9j_discovery_ts.h"
#include <string.h>

#define FRAME_BYTES (SCREEN_WIDTH * SCREEN_HEIGHT * sizeof(uint16_t))
_Static_assert(LCD_LAYER_0_ADDRESS == 0x200C0000U, "Check framebuffer reservation");

bool panel_clock_init(void)
{
    // STM32U5G9J-DK2 BSP example: MSI at 4 MHz, PLL1 at 160 MHz.
    __HAL_RCC_PWR_CLK_ENABLE();
    if (HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1) != HAL_OK ||
        HAL_PWREx_ConfigSupply(PWR_SMPS_SUPPLY) != HAL_OK) {
        return false;
    }
    RCC_OscInitTypeDef osc = {
        .OscillatorType = RCC_OSCILLATORTYPE_MSI | RCC_OSCILLATORTYPE_HSE,
        .MSIState = RCC_MSI_ON, .HSEState = RCC_HSE_ON,
        .MSIClockRange = RCC_MSIRANGE_4, .MSICalibrationValue = RCC_MSICALIBRATION_DEFAULT,
        .PLL = {
            .PLLState = RCC_PLL_ON, .PLLSource = RCC_PLLSOURCE_MSI,
            .PLLMBOOST = RCC_PLLMBOOST_DIV1, .PLLM = 1, .PLLN = 80,
            .PLLP = 2, .PLLQ = 2, .PLLR = 2, .PLLRGE = RCC_PLLVCIRANGE_0
        }
    };
    RCC_ClkInitTypeDef bus = {
        .ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_PCLK1 |
                     RCC_CLOCKTYPE_PCLK2 | RCC_CLOCKTYPE_PCLK3,
        .SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK,
        .AHBCLKDivider = RCC_SYSCLK_DIV1, .APB1CLKDivider = RCC_HCLK_DIV1,
        .APB2CLKDivider = RCC_HCLK_DIV1, .APB3CLKDivider = RCC_HCLK_DIV1
    };
    return HAL_RCC_OscConfig(&osc) == HAL_OK &&
           HAL_RCC_ClockConfig(&bus, FLASH_LATENCY_4) == HAL_OK &&
           HAL_ICACHE_Enable() == HAL_OK;
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    // Rotate each dirty rectangle into the LTDC framebuffer for upside-down mounting.
    uint16_t *frame = (uint16_t *)LCD_LAYER_0_ADDRESS;
    const uint16_t *src = (const uint16_t *)pixels;
    for (int y = area->y1; y <= area->y2; ++y) {
        uint16_t *row = frame + (SCREEN_HEIGHT - 1 - y) * SCREEN_WIDTH;
        for (int x = area->x1; x <= area->x2; ++x) {
            row[SCREEN_WIDTH - 1 - x] = *src++;
        }
    }
    lv_display_flush_ready(display);
}

static void read_touch(lv_indev_t *device, lv_indev_data_t *data)
{
    (void)device;
    TS_State_t state;
    if (BSP_TS_GetState(0, &state) == BSP_ERROR_NONE && state.TouchDetected) {
        data->point.x = SCREEN_WIDTH - 1 - (int)state.TouchX;
        data->point.y = SCREEN_HEIGHT - 1 - (int)state.TouchY;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

void panel_run(void (*log_message)(const char *message))
{
    log_message("U5 display init\r\n");
    void *frame = (void *)LCD_LAYER_0_ADDRESS;
    memset(frame, 0, FRAME_BYTES);
    if (BSP_LCD_InitEx(0, LCD_ORIENTATION_LANDSCAPE, LCD_PIXEL_FORMAT_RGB565,
                       SCREEN_WIDTH, SCREEN_HEIGHT) != BSP_ERROR_NONE) {
        log_message("LCD init failed\r\n");
        return;
    }
    lv_init();
    lv_tick_set_cb(HAL_GetTick);
    lv_display_t *display = lv_display_create(SCREEN_WIDTH, SCREEN_HEIGHT);
    static uint16_t lines[32][SCREEN_WIDTH] __attribute__((aligned(4)));
    lv_display_set_buffers(display, lines, NULL, sizeof(lines), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
#ifdef U5_LIVE
    if (!receiver_init()) {
        log_message("USART2 init failed\r\n");
        return;
    }
#else
    demo_start(1798729190000ULL); // Sample clock starts at 23:59:50 JST.
#endif
    lv_refr_now(display);
#ifndef U5_LIVE
    BSP_LCD_SetBrightness(0, 80);
#endif
    log_message("LCD 800x480 RGB565 ready\r\n");

    TS_Init_t touch = {.Width = SCREEN_WIDTH, .Height = SCREEN_HEIGHT,
                       .Orientation = TS_SWAP_NONE, .Accuracy = 0};
    if (BSP_TS_Init(0, &touch) == BSP_ERROR_NONE) {
        lv_indev_t *pointer = lv_indev_create();
        lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(pointer, read_touch);
        log_message("GT911 ready\r\n");
    } else {
        log_message("GT911 init failed\r\n");
    }
#ifndef U5_LIVE
    Scenario previous = NORMAL;
    const char *const labels[] = {"Normal\r\n", "Missing\r\n", "Stale\r\n"};
#endif
    for (;;) {
        lv_timer_handler();
#ifdef U5_LIVE
        receiver_poll(log_message);
#else
        if (previous != demo_current()) {
            previous = demo_current();
            log_message(labels[previous]);
        }
#endif
        HAL_Delay(5);
    }
}
