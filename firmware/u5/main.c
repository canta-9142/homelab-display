#include "stm32u5xx_hal.h"
#ifdef U5_DISPLAY
#include "panel.h"
#include <string.h>
#endif

// STM32U5G9J-DK2 (UM3223): LD3 on PD4, ST-LINK VCP TX on PA9.
#define GREEN_LED GPIO_PIN_4

static UART_HandleTypeDef console = {
    .Instance = USART1,
    .Init = {
        .BaudRate = 115200,
        .WordLength = UART_WORDLENGTH_8B,
        .StopBits = UART_STOPBITS_1,
        .Parity = UART_PARITY_NONE,
        .Mode = UART_MODE_TX,
        .HwFlowCtl = UART_HWCONTROL_NONE,
        .OverSampling = UART_OVERSAMPLING_16,
        .ClockPrescaler = UART_PRESCALER_DIV1,
    },
};

void SysTick_Handler(void)
{
    HAL_IncTick();
}

static void error_stop(void)
{
    __disable_irq();
    for (;;) {
        __WFI();
    }
}

#ifdef U5_DISPLAY
static void log_message(const char *message)
{
    HAL_UART_Transmit(&console, (const uint8_t *)message, strlen(message), 100);
}
#endif

int main(void)
{
    if (HAL_Init() != HAL_OK) {
        error_stop();
    }

#ifdef U5_DISPLAY
    if (!panel_clock_init()) {
        error_stop();
    }
#else
    __HAL_RCC_GPIOD_CLK_ENABLE();
    GPIO_InitTypeDef led = {.Pin = GREEN_LED, .Mode = GPIO_MODE_OUTPUT_PP};
    HAL_GPIO_Init(GPIOD, &led);
#endif

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART1_CLK_ENABLE();
    GPIO_InitTypeDef tx = {
        .Pin = GPIO_PIN_9,
        .Mode = GPIO_MODE_AF_PP,
        .Alternate = GPIO_AF7_USART1,
    };
    HAL_GPIO_Init(GPIOA, &tx);
    if (HAL_UART_Init(&console) != HAL_OK) {
        error_stop();
    }

#ifdef U5_DISPLAY
    panel_run(log_message);
    error_stop();
#else
    static const uint8_t message[] = "homelab-display U5\r\n";
    for (;;) {
        HAL_GPIO_TogglePin(GPIOD, GREEN_LED);
        if (HAL_UART_Transmit(&console, message, sizeof(message) - 1, 100) != HAL_OK) {
            error_stop();
        }
        HAL_Delay(500);
    }
#endif
}
