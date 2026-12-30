#include "wall_clock.h"

void wall_clock_advance(WallClock *clock, uint32_t now)
{
    uint32_t elapsed = now - clock->tick;
    clock->tick = now;
    if (!clock->utc_ms) return;

    // Slew small corrections at up to 10% so UART jitter can't repeat a flip.
    int limit = elapsed / 10;
    int step = clock->correction_ms;
    if (step > limit) step = limit;
    if (step < -limit) step = -limit;
    clock->correction_ms -= step;
    clock->utc_ms += (int64_t)elapsed + step;
}

static void correct(WallClock *clock, uint64_t utc, uint32_t now)
{
    wall_clock_advance(clock, now);
    int64_t delta = (int64_t)utc - (int64_t)clock->utc_ms;
    if (delta < -2000 || delta > 2000) {
        clock->utc_ms = utc;
        clock->correction_ms = 0;
    } else {
        clock->correction_ms = (int)delta;
    }
}

void wall_clock_ntp(WallClock *clock, uint64_t utc_ms, uint32_t received, uint32_t now)
{
    if (!valid_utc_ms(utc_ms) || clock->last_ntp_ms == utc_ms) return;
    clock->last_ntp_ms = utc_ms;
    correct(clock, utc_ms + (uint32_t)(now - received), now);
}

void wall_clock_sync(WallClock *clock, const MetricState *state, uint32_t now)
{
    // All channels in a query and their UART retransmissions share one evaluation.
    const MetricSample *sample = &state->sample;
    if (!state->has_sample || state->status != FETCH_OK ||
        sample->evaluated_ms <= clock->evaluated_ms) return;

    uint32_t age = metric_age_ms(state, now);
    if (age == UINT32_MAX || !valid_utc_ms(sample->observed_ms) ||
        !valid_utc_ms(sample->observed_ms + age)) return;

    clock->evaluated_ms = sample->evaluated_ms;
    correct(clock, sample->observed_ms + age, now);
}
