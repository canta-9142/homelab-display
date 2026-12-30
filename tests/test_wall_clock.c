#include "wall_clock.h"
#include <assert.h>
#include <stddef.h>

int main(void)
{
    WallClock clock = {0};
    MetricState state = {0};
    uint32_t now = UINT32_MAX - 500;
    wall_clock_advance(&clock, now);
    wall_clock_sync(&clock, &state, now);
    assert(!clock.utc_ms);

    const uint64_t midnight = 1798729200000ULL;
    MetricSample sample = {.observed_ms = midnight - 7500, .evaluated_ms = midnight - 2000};
    metric_update(&state, now, FETCH_OK, &sample);
    state.age_ms += 1000; // Time spent on the N6 before transmission.
    wall_clock_sync(&clock, &state, now);
    assert(clock.utc_ms == midnight - 1000);
    now += 1000;
    wall_clock_advance(&clock, now);
    assert(clock.utc_ms == midnight);

    state.age_ms += 200;
    wall_clock_sync(&clock, &state, now);
    assert(!clock.correction_ms); // Same query.
    now += 30000;
    sample.observed_ms += 30000;
    sample.evaluated_ms = midnight + 29950;
    metric_update(&state, now, FETCH_OK, &sample);
    wall_clock_sync(&clock, &state, now);
    assert(clock.utc_ms == midnight + 30000 && clock.correction_ms == -50);
    wall_clock_advance(&clock, now + 100);
    assert(clock.utc_ms == midnight + 30090);
    wall_clock_advance(&clock, now + 1000);
    assert(clock.utc_ms == midnight + 30950 && !clock.correction_ms);

    now += 90000;
    metric_update(&state, now, FETCH_TIMEOUT, NULL);
    wall_clock_advance(&clock, now);
    wall_clock_sync(&clock, &state, now);
    assert(clock.utc_ms == midnight + 119950);
    sample.observed_ms = sample.evaluated_ms = midnight + 130000;
    metric_update(&state, now, FETCH_OK, &sample);
    state.age_ms = UINT32_MAX;
    wall_clock_sync(&clock, &state, now);
    assert(clock.utc_ms == midnight + 119950);
    state.age_ms = 0;
    wall_clock_sync(&clock, &state, now);
    assert(clock.utc_ms == midnight + 130000);

    now += 30000;
    sample.observed_ms = sample.evaluated_ms = midnight + 160050;
    metric_update(&state, now, FETCH_OK, &sample);
    wall_clock_sync(&clock, &state, now);
    assert(clock.utc_ms == midnight + 160000 && clock.correction_ms == 50);
    wall_clock_advance(&clock, now + 1000);
    assert(clock.utc_ms == midnight + 161050 && !clock.correction_ms);

    WallClock ntp = {0};
    wall_clock_ntp(&ntp, midnight, UINT32_MAX - 24, 25);
    assert(ntp.utc_ms == midnight + 50);
    wall_clock_ntp(&ntp, midnight + 2000, 2020, 2070);
    assert(ntp.utc_ms == midnight + 2095 && ntp.correction_ms == -45);
    wall_clock_sync(&ntp, &state, now);
    assert(ntp.utc_ms == midnight + 160050);
}
