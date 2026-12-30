#include "backlight.h"

// The module's 12-bit AO falls as light increases. Keep the lower end dim
// while giving normal room lighting a brighter setting.
static unsigned brightness_for(int raw)
{
    const int bright = 250, room = 1750, dim = 2900, dark = 3400;
    if (raw <= bright) return 100;
    if (raw < room) return 70 + (room - raw) * 30 / (room - bright);
    if (raw < dim) return 15 + (dim - raw) * 55 / (dim - room);
    if (raw < dark) return 5 + (dark - raw) * 10 / (dark - dim);
    return 5;
}

void backlight_sample(Backlight *light, bool valid, uint16_t raw)
{
    if (valid) {
        bool first = !light->ready;
        light->failures = 0;
        light->ready = true;
        if (first) light->filtered = raw;
        else light->filtered += ((int)raw - light->filtered) / 6;

        unsigned target = brightness_for(light->filtered);
        // Ignore small fluctuations but always reach the two calibration limits.
        if (first || target == 5 || target == 100 ||
            target >= light->target + 3 || light->target >= target + 3) {
            light->target = target;
        }
    } else {
        if (light->failures < 10) ++light->failures;
        if (!light->ready || light->failures == 10) {
            light->ready = false;
            light->target = BACKLIGHT_FALLBACK;
        }
    }
    if (light->manual) return;
    // Set the startup level before the first frame, then fade at up to 30%/s.
    if (!light->level) light->level = light->target;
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
