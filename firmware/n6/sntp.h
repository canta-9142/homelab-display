#pragma once

#include <stddef.h>
#include <stdint.h>

#define SNTP_BYTES 48

void sntp_request(uint8_t packet[SNTP_BYTES], uint32_t tick_ms);
uint64_t sntp_reply(const uint8_t *packet, size_t size, const uint8_t request[SNTP_BYTES],
                    uint32_t round_trip_ms);
