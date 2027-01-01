#include "backlight.h"
#include <assert.h>

static void settle(Backlight *light, uint16_t raw, unsigned expected)
{
    for (unsigned i = 0; i < 80; ++i) {
        unsigned before = light->level;
        backlight_sample(light, true, raw);
        assert(light->level <= 100);
        assert(light->level <= before + 3 && before <= light->level + 3);
    }
    assert(light->level == expected);
}

int main(void)
{
    Backlight light = {0};
    backlight_sample(&light, true, 700);
    assert(light.level == 83 && light.ready && !light.manual);
    for (unsigned i = 0; i < 100; ++i) {
        backlight_sample(&light, true, i % 2 ? 740 : 660);
        assert(light.level == 83);
    }
    Backlight room = {0};
    backlight_sample(&room, true, 1600);
    assert(room.level == 42);
    Backlight dim = {0};
    backlight_sample(&dim, true, 2900);
    assert(dim.level == 12);
    Backlight bright = {0};
    backlight_sample(&bright, true, 500);
    assert(bright.level == 100);
    settle(&light, 3510, BACKLIGHT_AUTO_MIN);
    settle(&light, 200, 100);
    settle(&light, 3800, BACKLIGHT_AUTO_MIN);
    settle(&light, 4095, 0);
    settle(&light, 3800, 0);
    settle(&light, 3600, BACKLIGHT_AUTO_MIN);
    settle(&light, 0, 100);

    for (unsigned level = 20; level <= 100; level += 20) {
        backlight_cycle(&light);
        assert(light.manual && light.level == level);
        for (unsigned i = 0; i < 20; ++i) backlight_sample(&light, true, 4095);
        assert(light.level == level);
    }
    backlight_cycle(&light);
    assert(!light.manual);
    settle(&light, 4095, 0);

    for (unsigned i = 0; i < 9; ++i) backlight_sample(&light, false, 0);
    assert(light.ready && light.level == 0);
    for (unsigned i = 0; i < 50; ++i) backlight_sample(&light, false, 0);
    assert(!light.ready && light.level == BACKLIGHT_FALLBACK);
    settle(&light, 700, 83);
    assert(light.ready);
    light = (Backlight){0};
    backlight_sample(&light, false, 0);
    assert(light.level == BACKLIGHT_FALLBACK);
    backlight_cycle(&light);
    backlight_sample(&light, false, 0);
    assert(light.level == 20);
    Backlight dark = {0};
    backlight_sample(&dark, true, 4031);
    assert(dark.ready && dark.level == 0);
}
