#pragma once

#include "lvgl.h"
#include "snapshot.h"
#include "history.h"

#define SCREEN_WIDTH 800
#define SCREEN_HEIGHT 480

typedef struct {
    Receiver rx;
    History history[NODE_COUNT][METRIC_COUNT];
} Dashboard;

typedef enum { NORMAL, MISSING, STALE } Scenario;

enum { CI_VIEW = -2, OVERVIEW = -1 };

lv_obj_t *dashboard_start(Dashboard *model, bool demo);
void dashboard_render(uint32_t now);
int dashboard_selection(void);
unsigned dashboard_brightness(void);
void demo_start(void);
void demo_select(Scenario scenario);
Scenario demo_current(void);
