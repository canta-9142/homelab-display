#pragma once

#include <stdbool.h>
#include <stdint.h>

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
    uint16_t cpu_hundredths; // 0..10000 represents 0.00..100.00 percent.
} CpuSample;

// Zero-initialize one per node. A failed fetch never replaces the last sample.
typedef struct {
    CpuSample sample;
    FetchStatus status;
    bool has_sample;
    uint32_t age_ms;
    uint32_t last_tick_ms;
} CpuState;

void cpu_update(CpuState *state, uint32_t now_ms, FetchStatus status, const CpuSample *sample);
uint32_t cpu_age_ms(const CpuState *state, uint32_t now_ms);
bool cpu_is_stale(const CpuState *state, uint32_t now_ms, uint32_t limit_ms);
const char *fetch_status_name(FetchStatus status);
