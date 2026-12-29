#pragma once

#include <stdbool.h>
#include <stdint.h>

bool panel_clock_init(void);
void panel_run(void (*log_message)(const char *message));
