#include "panel.h"
#include "dashboard.h"
#include "stm32u5xx_hal.h"
#include <stdio.h>

// One producer (USART2) and one consumer (the LVGL loop). One full escaped
// frame fits even if LVGL is busy for the entire transmission.
static volatile uint8_t fifo[256];
static volatile uint8_t head, tail;
static Receiver receiver;

void USART2_IRQHandler(void)
{
    uint32_t status = USART2->ISR;
    if (status & (USART_ISR_ORE | USART_ISR_NE | USART_ISR_FE)) {
        USART2->ICR = USART_ICR_ORECF | USART_ICR_NECF | USART_ICR_FECF;
    }
    if (status & USART_ISR_RXNE_RXFNE) {
        uint8_t byte = USART2->RDR;
        uint8_t next = head + 1;
        if (next != tail) {
            fifo[head] = byte;
            head = next;
        }
    }
}

bool receiver_init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART2_CLK_ENABLE();
    GPIO_InitTypeDef rx = {.Pin = GPIO_PIN_3, .Mode = GPIO_MODE_AF_PP,
                           .Pull = GPIO_PULLUP, .Alternate = GPIO_AF7_USART2};
    HAL_GPIO_Init(GPIOA, &rx);
    UART_HandleTypeDef uart = {
        .Instance = USART2,
        .Init = {.BaudRate = 115200, .WordLength = UART_WORDLENGTH_8B,
                 .StopBits = UART_STOPBITS_1, .Parity = UART_PARITY_NONE,
                 .Mode = UART_MODE_RX, .OverSampling = UART_OVERSAMPLING_16,
                 .ClockPrescaler = UART_PRESCALER_DIV1}
    };
    if (HAL_UART_Init(&uart) != HAL_OK) {
        return false;
    }
    HAL_NVIC_SetPriority(USART2_IRQn, 3, 0);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
    SET_BIT(USART2->CR1, USART_CR1_RXNEIE_RXFNEIE);
    live_render(U5_INSTANCE, &receiver, HAL_GetTick());
    return true;
}

void receiver_poll(void (*log_message)(const char *))
{
    static uint32_t last_draw;
    static bool connected;
    uint32_t now = HAL_GetTick();
    bool changed = false;
    while (tail != head) {
        uint8_t byte = fifo[tail++];
        if (snapshot_feed(&receiver, U5_INSTANCE, byte, now)) {
            changed = true;
        }
    }
    bool online = snapshot_online(&receiver, now);
    if (changed || online != connected || now - last_draw >= 1000) {
        live_render(U5_INSTANCE, &receiver, now);
        last_draw = now;
        if (changed || online != connected) {
            const CpuState *cpu = &receiver.cpu;
            char line[160];
            snprintf(line, sizeof(line),
                     "UART=%s fetch=%s valid=%d cpu100=%u obs=%lu.%03lu age=%lu stale=%d\r\n",
                     online ? "ok" : "lost", fetch_status_name(cpu->status), cpu->has_sample,
                     cpu->sample.cpu_hundredths, (unsigned long)(cpu->sample.observed_ms / 1000),
                     (unsigned long)(cpu->sample.observed_ms % 1000),
                     (unsigned long)cpu_age_ms(cpu, now), cpu_is_stale(cpu, now, CPU_STALE_MS));
            log_message(line);
        }
        connected = online;
    }
}
