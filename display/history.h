#pragma once
#include "telemetry.h"

#define WINDOW_MS 900000U
#define HISTORY_SIZE 31
#define MAX_INTERVAL_MS 45000U

typedef struct {
    uint64_t observed_ms;
    uint16_t hundredths;
} Point;

typedef struct {
    Point points[HISTORY_SIZE];
    unsigned count;
} History;

void history_add(History *history, const MetricState *state);
