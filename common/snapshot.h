#pragma once

#include "telemetry.h"
#include <stddef.h>

#define SNAPSHOT_MAX_ID 64
#define SNAPSHOT_BYTES (26 + SNAPSHOT_MAX_ID + 2)
#define SNAPSHOT_WIRE_MAX (2 + 2 * SNAPSHOT_BYTES)
#define UART_TIMEOUT_MS 6500U
#define CPU_STALE_MS 90000U

typedef struct {
    uint8_t bytes[SNAPSHOT_BYTES];
    size_t used;
    bool escape;
    bool active;
    bool received;
    uint32_t last_frame_ms;
    CpuState cpu;
} Receiver;

size_t snapshot_encode(uint8_t out[SNAPSHOT_WIRE_MAX], const char *node,
                       const CpuState *state, uint32_t now);
bool snapshot_feed(Receiver *rx, const char *node, uint8_t byte, uint32_t now);
bool snapshot_online(const Receiver *rx, uint32_t now);
