#include "backlight.h"
#include <math.h>

// The module's 12-bit AO falls as light increases.
static unsigned brightness_for(int raw)
{
    const int bright = 500, dark = 3400;
    if (raw <= bright) return 100;
    if (raw >= dark) return BACKLIGHT_AUTO_MIN;

    float fraction = logf((float)dark / raw) / logf((float)dark / bright);
    return BACKLIGHT_AUTO_MIN + (unsigned)((100 - BACKLIGHT_AUTO_MIN) * fraction);
}

void backlight_sample(Backlight *light, bool valid, uint16_t raw)
{
    bool started = light->ready || light->failures;
    if (valid) {
        bool first = !light->ready;
        light->failures = 0;
        light->ready = true;
        if (first) light->filtered = raw;
        else light->filtered += ((int)raw - light->filtered) / 6;

        // Use separate thresholds so small fluctuations cannot toggle the backlight.
        if (light->filtered >= 3900) light->auto_off = true;
        else if (light->filtered <= 3650) light->auto_off = false;

        unsigned target = light->auto_off ? 0 : brightness_for(light->filtered);
        // Ignore small fluctuations but always reach off and the calibration limits.
        if (first || target == 0 || target == BACKLIGHT_AUTO_MIN || target == 100 ||
            target >= light->target + 3 || light->target >= target + 3) {
            light->target = target;
        }
    } else {
        if (light->failures < 10) ++light->failures;
        if (!light->ready || light->failures == 10) {
            light->ready = false;
            light->auto_off = false;
            light->target = BACKLIGHT_FALLBACK;
        }
    }
    if (light->manual) return;
    // Set the startup level before the first frame, then fade at up to 30%/s.
    if (!started) light->level = light->target;
    else if (light->level + 3 < light->target) light->level += 3;
    else if (light->level > light->target + 3) light->level -= 3;
    else light->level = light->target;
}

void backlight_cycle(Backlight *light)
{
    if (!light->manual) {
        light->manual = true;
        light->level = 20;
    } else if (light->level < 100) {
        light->level += 20;
    } else {
        light->manual = false;
    }
}
