#include "panel.h"
#include "dashboard.h"
#include "stm32u5xx_hal.h"
#include "stm32u5g9j_discovery_lcd.h"
#include <stdio.h>

// One producer (USART2) and one consumer (the LVGL loop). One full escaped
// frame fits even if LVGL is busy for the entire transmission.
#define FIFO_SIZE 8192
_Static_assert(FIFO_SIZE > TIME_WIRE_MAX + CI_RUN_WIRE_MAX + CI_WIRE_MAX + NODE_COUNT * METRIC_COUNT * SNAPSHOT_WIRE_MAX, "UART burst");
static volatile uint8_t fifo[FIFO_SIZE];
static volatile unsigned head, tail;
static Dashboard dashboard;
static bool ambient_ready;
static uint32_t last_sample;
static uint16_t raw;
static int applied_level = -1;

static void sample_light(uint32_t now)
{
    last_sample = now;
    bool valid = ambient_ready && ambient_read(&raw);
    dashboard_ambient(valid, raw);
}

static void apply_light(void)
{
    unsigned level = dashboard.light.level;
    if (applied_level != (int)level && BSP_LCD_SetBrightness(0, level) == BSP_ERROR_NONE) {
        applied_level = (int)level;
    }
}

void USART2_IRQHandler(void)
{
    uint32_t status = USART2->ISR;
    if (status & (USART_ISR_ORE | USART_ISR_NE | USART_ISR_FE)) {
        USART2->ICR = USART_ICR_ORECF | USART_ICR_NECF | USART_ICR_FECF;
    }
    if (status & USART_ISR_RXNE_RXFNE) {
        uint8_t byte = USART2->RDR;
        unsigned next = (head + 1) % FIFO_SIZE;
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
    ambient_ready = ambient_init();
    dashboard_start(&dashboard, false);
    sample_light(HAL_GetTick());
    apply_light();
    dashboard_render(HAL_GetTick());
    return true;
}

void receiver_poll(void (*log_message)(const char *))
{
    static uint32_t last_draw;
    static uint32_t burst_start;
    static bool pending;
    uint32_t now = HAL_GetTick();
    if (now - last_sample >= BACKLIGHT_INTERVAL_MS) sample_light(now);
    const Backlight *light = &dashboard.light;
    apply_light();
    static uint32_t last_light_log;
    static bool manual;
    if (now - last_light_log >= 1000 || manual != light->manual) {
        last_light_log = now;
        manual = light->manual;
        char line[72];
        snprintf(line, sizeof(line), "CdS raw=%u level=%d mode=%s%s\r\n", raw, applied_level,
                 manual ? "manual" : "auto", light->ready ? "" : " ADC error");
        log_message(line);
    }
    uint32_t previous_ci = dashboard.rx.ci_received_ms;
    while (tail != head) {
        uint8_t byte = fifo[tail];
        tail = (tail + 1) % FIFO_SIZE;
        if (snapshot_feed(&dashboard.rx, byte, now) && !pending) {
            burst_start = now;
            pending = true;
        }
    }
    static bool using_ntp;
    if (using_ntp != ntp_online(&dashboard.rx, now)) {
        using_ntp = !using_ntp;
        if (using_ntp) {
            char line[48];
            uint64_t utc = dashboard.rx.ntp_utc_ms;
            snprintf(line, sizeof(line), "Clock NTP UTC %lu.%03lu\r\n",
                     (unsigned long)(utc / 1000), (unsigned long)(utc % 1000));
            log_message(line);
        } else {
            log_message("Clock NTP lost, using Prometheus or local timer\r\n");
        }
    }
    if (previous_ci != dashboard.rx.ci_received_ms) {
        char line[64];
        snprintf(line, sizeof(line), "CI %s active=%u\r\n",
                 fetch_status_name(dashboard.rx.ci.status), dashboard.rx.ci.total);
        log_message(line);
    }
    // All six frames normally arrive in about 20 ms. Never block LVGL on a lost frame.
    bool changed = pending && now - burst_start >= 50;
    if (changed || (!pending && now - last_draw >= 1000)) {
        pending = false;
        dashboard_render(now);
        last_draw = now;
    }
    static int selection = -1;
    if (selection != dashboard_selection()) {
        selection = dashboard_selection();
        log_message(selection == CLOCK_VIEW ? "Clock" : selection == CI_VIEW ? "Nix CI" :
                    selection == OVERVIEW ? "Overview" : nodes[selection].id);
        log_message("\r\n");
    }
    static uint32_t last_log;
    if (changed && now - last_log >= 1900) {
        last_log = now;
        for (int n = 0; n < NODE_COUNT; ++n) {
            const Channel *channels = dashboard.rx.channels[n];
            char line[128];
            snprintf(line, sizeof(line), "%s cpu=%s/%u mem=%s/%u age=%lu\r\n", nodes[n].id,
                     fetch_status_name(channels[0].state.status), channels[0].state.sample.hundredths,
                     fetch_status_name(channels[1].state.status), channels[1].state.sample.hundredths,
                     (unsigned long)metric_age_ms(&channels[0].state, now));
            log_message(line);
        }
    }
}
