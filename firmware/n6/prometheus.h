#pragma once

#include <stddef.h>
#include "telemetry.h"

#define PROM_BODY_LIMIT 2048
#define CI_BODY_LIMIT 8192

typedef struct {
    FetchStatus status;
    MetricSample sample;
} Result;

typedef struct {
    Result items[NODE_COUNT][METRIC_COUNT];
} Readings;

// The return value describes the envelope. Each metric has a separate status.
FetchStatus prom_parse(const char *body, size_t size, Readings *out);

FetchStatus prom_parse_ci(const char *body, size_t size, CiSnapshot *out);

FetchStatus forgejo_parse_latest_run(const char *body, size_t size, CiRun *out);
