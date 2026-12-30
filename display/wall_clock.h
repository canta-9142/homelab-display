#pragma once

#include "telemetry.h"

typedef struct {
    uint64_t utc_ms; // Zero until the first valid observation.
    uint64_t evaluated_ms;
    uint64_t last_ntp_ms;
    uint32_t tick;
    int correction_ms;
} WallClock;

void wall_clock_advance(WallClock *clock, uint32_t now);
void wall_clock_ntp(WallClock *clock, uint64_t utc_ms, uint32_t received, uint32_t now);
void wall_clock_sync(WallClock *clock, const MetricState *state, uint32_t now);
