#pragma once

#include "lvgl.h"
#include "snapshot.h"

#define SCREEN_WIDTH 800
#define SCREEN_HEIGHT 480
#define NODE_COUNT 3

typedef struct {
    const char *name;
    CpuState cpu;
    bool has_memory;
    uint16_t memory_hundredths;
} Node;

typedef enum { NORMAL, MISSING, STALE } Scenario;

void dashboard_render(const Node nodes[NODE_COUNT], uint32_t now_ms);
void live_render(const char *name, const Receiver *rx, uint32_t now);
void demo_start(void);
void demo_select(Scenario scenario);
Scenario demo_current(void);
