#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BACKLIGHT_INTERVAL_MS 100U
#define BACKLIGHT_AUTO_MIN 5U
#define BACKLIGHT_FALLBACK 80U

typedef struct {
    unsigned level, target;
    unsigned failures;
    int filtered;
    bool manual, ready, auto_off;
} Backlight;

void backlight_sample(Backlight *light, bool valid, uint16_t raw);
void backlight_cycle(Backlight *light);
