#include "history.h"
#include <string.h>

void history_add(History *history, const MetricState *state)
{
    const MetricSample *sample = &state->sample;
    if (!state->has_sample || (history->count &&
        sample->observed_ms <= history->points[history->count - 1].observed_ms)) {
        return;
    }
    if (history->count == HISTORY_SIZE) {
        --history->count;
        memmove(history->points, history->points + 1, sizeof(Point) * history->count);
    }
    history->points[history->count++] = (Point){sample->observed_ms, sample->hundredths};
}
