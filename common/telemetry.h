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

#define CI_LIMIT 12
#define CI_JOB_BYTES 32
#define CI_KIND_BYTES 16
#define CI_ACTIVITY_BYTES 80
#define CI_STALE_MS 15000U

#define CI_RUN_STALE_MS 45000U

typedef enum {
    CI_RUN_UNKNOWN,
    CI_RUN_SUCCESS,
    CI_RUN_FAILURE,
    CI_RUN_RUNNING,
    CI_RUN_WAITING,
    CI_RUN_CANCELLED,
    CI_RUN_SKIPPED,
    CI_RUN_BLOCKED,
} CiRunStatus;

typedef struct {
    uint32_t number;
    CiRunStatus status;
} CiRun;

typedef struct {
    uint32_t run, elapsed_s;
    uint16_t attempt;
    char job[CI_JOB_BYTES], kind[CI_KIND_BYTES], activity[CI_ACTIVITY_BYTES];
} CiTask;

typedef struct {
    FetchStatus status;
    uint16_t total;
    CiTask tasks[CI_LIMIT];
} CiSnapshot;

static inline unsigned ci_count(const CiSnapshot *ci)
{
    return ci->total < CI_LIMIT ? ci->total : CI_LIMIT;
}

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

// Unix milliseconds from 2020 through 2099.
static inline bool valid_utc_ms(uint64_t utc_ms)
{
    return utc_ms >= 1577836800000ULL && utc_ms < 4102444800000ULL;
}
