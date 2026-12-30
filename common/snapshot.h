#pragma once

#include "telemetry.h"
#include <stddef.h>

#define SNAPSHOT_MAX_ID 64
#define SNAPSHOT_BYTES (26 + SNAPSHOT_MAX_ID + 2)
#define SNAPSHOT_WIRE_MAX (2 + 2 * SNAPSHOT_BYTES)
#define UART_TIMEOUT_MS 6500U
#define METRIC_STALE_MS 90000U

typedef struct {
    bool received;
    uint32_t last_frame_ms;
    MetricState state;
} Channel;

typedef struct {
    uint8_t bytes[SNAPSHOT_BYTES];
    size_t used;
    bool escape;
    bool active;
    Channel channels[NODE_COUNT][METRIC_COUNT];
} Receiver;

size_t snapshot_encode(uint8_t out[SNAPSHOT_WIRE_MAX], const char *node, Metric metric,
                       const MetricState *state, uint32_t now);
// Returns the updated channel, or NULL until a complete valid frame arrives.
Channel *snapshot_feed(Receiver *rx, uint8_t byte, uint32_t now);
bool snapshot_online(const Channel *channel, uint32_t now);
