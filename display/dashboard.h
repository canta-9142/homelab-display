#pragma once

#include "lvgl.h"
#include "snapshot.h"
#include "history.h"
#include "backlight.h"

#define SCREEN_WIDTH 800
#define SCREEN_HEIGHT 480

typedef struct {
    Receiver rx;
    History history[NODE_COUNT][METRIC_COUNT];
    Backlight light;
} Dashboard;

typedef enum { NORMAL, MISSING, STALE } Scenario;

enum { CLOCK_VIEW = -3, CI_VIEW = -2, OVERVIEW = -1 };

lv_obj_t *dashboard_start(Dashboard *model, bool demo);
void dashboard_render(uint32_t now);
int dashboard_selection(void);
void dashboard_ambient(bool valid, uint16_t raw);
void dashboard_demo_time(uint64_t utc_ms);
void demo_start(uint64_t utc_ms);
void demo_select(Scenario scenario);
Scenario demo_current(void);
