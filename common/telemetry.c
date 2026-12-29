#include "telemetry.h"

const char *fetch_status_name(FetchStatus status)
{
    static const char *const names[] = {
        "pending", "ok", "empty", "timeout", "network", "http", "invalid", "too_large"
    };
    return (unsigned)status < sizeof(names) / sizeof(names[0]) ? names[status] : "unknown";
}

uint32_t cpu_age_ms(const CpuState *state, uint32_t now_ms)
{
    // Unsigned subtraction handles local tick rollover between polls.
    uint32_t elapsed = now_ms - state->last_tick_ms;
    return elapsed > UINT32_MAX - state->age_ms ? UINT32_MAX : state->age_ms + elapsed;
}

bool cpu_is_stale(const CpuState *state, uint32_t now_ms, uint32_t limit_ms)
{
    return state->has_sample && cpu_age_ms(state, now_ms) >= limit_ms;
}

void cpu_update(CpuState *state, uint32_t now_ms, FetchStatus status, const CpuSample *sample)
{
    uint32_t age = cpu_age_ms(state, now_ms);
    state->last_tick_ms = now_ms;
    state->age_ms = age;
    state->status = status;
    if (status != FETCH_OK) {
        return;
    }
    if (!sample || !sample->observed_ms || sample->observed_ms > sample->evaluated_ms ||
        sample->cpu_hundredths > 10000 ||
        (state->has_sample && sample->observed_ms < state->sample.observed_ms)) {
        state->status = FETCH_INVALID;
        return;
    }

    uint64_t measured = sample->evaluated_ms - sample->observed_ms;
    if (state->has_sample && sample->observed_ms == state->sample.observed_ms && measured < age) {
        measured = age;
    }
    state->age_ms = measured > UINT32_MAX ? UINT32_MAX : (uint32_t)measured;
    state->sample = *sample;
    state->has_sample = true;
}
