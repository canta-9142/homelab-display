#include "../display/history.h"

#include <assert.h>
#include <stddef.h>

int main(void)
{
    History history = {0};
    MetricState state = {0};
    history_add(&history, &state);
    assert(!history.count);

    // Two months of 30-second scrapes, including a local tick rollover.
    const uint32_t samples = 60U * 24 * 60 * 2;
    for (uint32_t i = 1; i <= samples; ++i) {
        uint64_t stamp = 1798595008403ULL + 30000ULL * i;
        MetricSample sample = {stamp + 1200, stamp, i % 10001};
        uint32_t tick = i * 30000U;
        metric_update(&state, tick, FETCH_OK, &sample);
        history_add(&history, &state);
        metric_update(&state, tick + 2000, FETCH_OK, &sample);
        history_add(&history, &state);
        assert(history.count == (i < HISTORY_SIZE ? i : HISTORY_SIZE));
        assert(history.points[history.count - 1].observed_ms == stamp);
        assert(metric_age_ms(&state, tick + 3000) == 4200);
    }
    uint64_t last = state.sample.observed_ms;
    assert(history.points[0].observed_ms == last - WINDOW_MS);
    metric_update(&state, samples * 30000U + 30000, FETCH_TIMEOUT, NULL);
    history_add(&history, &state);
    assert(history.points[0].observed_ms == last - WINDOW_MS);
    MetricSample next = {last + 61000, last + 60000, 0};
    metric_update(&state, samples * 30000U + 60000, FETCH_OK, &next);
    history_add(&history, &state);
    assert(history.points[HISTORY_SIZE - 1].hundredths == 0);
    assert(next.observed_ms - history.points[HISTORY_SIZE - 2].observed_ms > MAX_INTERVAL_MS);
}
