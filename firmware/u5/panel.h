#pragma once

#include <stdbool.h>
#include <stdint.h>

bool panel_clock_init(void);
void panel_run(void (*log_message)(const char *message));

#ifdef U5_LIVE
bool ambient_init(void);
bool ambient_read(uint16_t *raw);
bool receiver_init(void);
void receiver_poll(void (*log_message)(const char *));
#endif
