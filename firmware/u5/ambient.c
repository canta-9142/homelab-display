#include "panel.h"
#include "stm32u5xx_hal.h"

// STM32U5G9J-DK2 CN1 pin 14, PC0 / ADC1_IN1. The module supplies its own divider.
static ADC_HandleTypeDef adc = {
    .Instance = ADC1,
    .Init = {
        .ClockPrescaler = ADC_CLOCK_ASYNC_DIV16,
        .Resolution = ADC_RESOLUTION_12B,
        .ScanConvMode = ADC_SCAN_DISABLE,
        .EOCSelection = ADC_EOC_SINGLE_CONV,
        .NbrOfConversion = 1,
        .ExternalTrigConv = ADC_SOFTWARE_START,
        .TriggerFrequencyMode = ADC_TRIGGER_FREQ_LOW,
        .Overrun = ADC_OVR_DATA_OVERWRITTEN,
        .ConversionDataManagement = ADC_CONVERSIONDATA_DR,
    },
};

bool ambient_init(void)
{
    HAL_PWREx_EnableVddA();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    GPIO_InitTypeDef pin = {.Pin = GPIO_PIN_0, .Mode = GPIO_MODE_ANALOG, .Pull = GPIO_NOPULL};
    HAL_GPIO_Init(GPIOC, &pin);
    __HAL_RCC_ADCDAC_CONFIG(RCC_ADCDACCLKSOURCE_HCLK);
    __HAL_RCC_ADC12_CLK_ENABLE();
    ADC_ChannelConfTypeDef channel = {
        .Channel = ADC_CHANNEL_1,
        .Rank = ADC_REGULAR_RANK_1,
        .SamplingTime = ADC_SAMPLETIME_814CYCLES,
        .SingleDiff = ADC_SINGLE_ENDED,
        .OffsetNumber = ADC_OFFSET_NONE,
    };
    return HAL_ADC_Init(&adc) == HAL_OK &&
           HAL_ADC_ConfigChannel(&adc, &channel) == HAL_OK &&
           HAL_ADCEx_Calibration_Start(&adc, ADC_CALIB_OFFSET, ADC_SINGLE_ENDED) == HAL_OK;
}

bool ambient_read(uint16_t *raw)
{
    if (HAL_ADC_Start(&adc) != HAL_OK) return false;
    bool ready = HAL_ADC_PollForConversion(&adc, 2) == HAL_OK;
    if (ready) *raw = HAL_ADC_GetValue(&adc);
    return HAL_ADC_Stop(&adc) == HAL_OK && ready;
}
