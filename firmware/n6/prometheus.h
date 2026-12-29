#pragma once

#include <stddef.h>
#include "telemetry.h"

#define PROM_BODY_LIMIT 2048

FetchStatus prom_parse(const char *body, size_t size, const char *instance, CpuSample *sample);
