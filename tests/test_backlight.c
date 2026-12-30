#include "backlight.h"
#include <assert.h>

static void settle(Backlight *light, uint16_t raw, unsigned expected)
{
    for (unsigned i = 0; i < 80; ++i) {
        unsigned before = light->level;
        backlight_sample(light, true, raw);
        assert(light->level >= 5 && light->level <= 100);
        assert(light->level <= before + 3 && before <= light->level + 3);
    }
    assert(light->level == expected);
}

int main(void)
{
    Backlight light = {0};
    backlight_sample(&light, true, 700);
    assert(light.level == 91 && light.ready && !light.manual);
    for (unsigned i = 0; i < 100; ++i) {
        backlight_sample(&light, true, i % 2 ? 740 : 660);
        assert(light.level == 91);
    }
    Backlight room = {0};
    backlight_sample(&room, true, 1600);
    assert(room.level == 73);
    Backlight dim = {0};
    backlight_sample(&dim, true, 2900);
    assert(dim.level == 15);
    settle(&light, 3510, 5);
    settle(&light, 200, 100);
    settle(&light, 4095, 5);
    settle(&light, 0, 100);

    for (unsigned level = 20; level <= 100; level += 20) {
        backlight_cycle(&light);
        assert(light.manual && light.level == level);
        for (unsigned i = 0; i < 20; ++i) backlight_sample(&light, true, 3500);
        assert(light.level == level);
    }
    backlight_cycle(&light);
    assert(!light.manual);
    settle(&light, 3500, 5);

    for (unsigned i = 0; i < 9; ++i) backlight_sample(&light, false, 0);
    assert(light.ready && light.level == 5);
    for (unsigned i = 0; i < 50; ++i) backlight_sample(&light, false, 0);
    assert(!light.ready && light.level == BACKLIGHT_FALLBACK);
    settle(&light, 700, 91);
    assert(light.ready);
    light = (Backlight){0};
    backlight_sample(&light, false, 0);
    assert(light.level == BACKLIGHT_FALLBACK);
    backlight_cycle(&light);
    backlight_sample(&light, false, 0);
    assert(light.level == 20);
}
