#pragma once

#include <stdbool.h>
#include <stdint.h>

#define NODE_COUNT 3
typedef enum { METRIC_CPU, METRIC_MEMORY, METRIC_COUNT } Metric;
typedef struct {
    const char *id;
    const char *name;
} NodeConfig;
extern const NodeConfig nodes[NODE_COUNT];

typedef enum {
    FETCH_PENDING,
    FETCH_OK,
    FETCH_EMPTY,
    FETCH_TIMEOUT,
    FETCH_NETWORK,
    FETCH_HTTP,
    FETCH_INVALID,
    FETCH_TOO_LARGE,
} FetchStatus;

typedef struct {
    uint64_t evaluated_ms;
    uint64_t observed_ms;
    uint16_t hundredths; // 0..10000 represents 0.00..100.00 percent.
} MetricSample;

// Zero-initialize one per metric and node. A failed fetch never replaces the last sample.
typedef struct {
    MetricSample sample;
    FetchStatus status;
    bool has_sample;
    uint32_t age_ms;
    uint32_t last_tick_ms;
} MetricState;

void metric_update(MetricState *state, uint32_t now_ms, FetchStatus status, const MetricSample *sample);
uint32_t metric_age_ms(const MetricState *state, uint32_t now_ms);
bool metric_is_stale(const MetricState *state, uint32_t now_ms, uint32_t limit_ms);
const char *fetch_status_name(FetchStatus status);
