#pragma once

#include "lvgl.h"

void flip_create(lv_obj_t *parent);
void flip_update(uint64_t utc_ms, lv_obj_t *date, bool entering);
