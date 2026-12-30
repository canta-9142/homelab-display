#pragma once

#include <stddef.h>
#include "telemetry.h"

#define PROM_BODY_LIMIT 2048

typedef struct {
    FetchStatus status;
    MetricSample sample;
} Result;

typedef struct {
    Result items[NODE_COUNT][METRIC_COUNT];
} Readings;

// The return value describes the envelope. Each metric has a separate status.
FetchStatus prom_parse(const char *body, size_t size, Readings *out);
