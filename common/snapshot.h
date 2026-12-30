#pragma once

#include "telemetry.h"
#include <stddef.h>

#define SNAPSHOT_MAX_ID 64
#define SNAPSHOT_BYTES (26 + SNAPSHOT_MAX_ID + 2)
#define SNAPSHOT_WIRE_MAX (2 + 2 * SNAPSHOT_BYTES)
#define CI_TASK_BYTES (10 + CI_JOB_BYTES + CI_KIND_BYTES + CI_ACTIVITY_BYTES)
#define CI_BYTES (5 + CI_LIMIT * CI_TASK_BYTES + 2)
#define CI_WIRE_MAX (2 + 2 * CI_BYTES)
#define UART_TIMEOUT_MS 6500U
#define METRIC_STALE_MS 90000U

typedef struct {
    bool received;
    uint32_t last_frame_ms;
    MetricState state;
} Channel;

typedef struct {
    uint8_t bytes[CI_BYTES];
    CiSnapshot ci;
    uint32_t ci_received_ms;
    size_t used;
    bool escape;
    bool active;
    Channel channels[NODE_COUNT][METRIC_COUNT];
} Receiver;

size_t snapshot_encode(uint8_t out[SNAPSHOT_WIRE_MAX], const char *node, Metric metric,
                       const MetricState *state, uint32_t now);
size_t ci_encode(uint8_t out[CI_WIRE_MAX], const CiSnapshot *ci);
// Returns an updated node channel or NULL. CI frames update rx->ci independently.
Channel *snapshot_feed(Receiver *rx, uint8_t byte, uint32_t now);
bool snapshot_online(const Channel *channel, uint32_t now);
