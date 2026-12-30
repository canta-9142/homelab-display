#include "snapshot.h"
#include <string.h>

// Version 1, CPU in hundredths of one percent. All integers are little endian.
// A flag on each end allows a fresh packet to follow a truncated one.
enum { FLAG = 0x7e, ESC = 0x7d, VERSION = 1, CPU_PERCENT = 1, ID_OFFSET = 26 };

static uint16_t crc16(const uint8_t *p, size_t len)
{
    uint16_t crc = 0xffff;
    while (len--) {
        crc ^= (uint16_t)*p++ << 8;
        for (int i = 0; i < 8; ++i) {
            crc = (crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0);
        }
    }
    return crc;
}

static void put(uint8_t *p, uint64_t value, unsigned size)
{
    for (unsigned i = 0; i < size; ++i) {
        p[i] = (uint8_t)value;
        value >>= 8;
    }
}

static uint64_t get(const uint8_t *p, unsigned size)
{
    uint64_t value = 0;
    while (size) {
        value = (value << 8) | p[--size];
    }
    return value;
}

size_t snapshot_encode(uint8_t out[SNAPSHOT_WIRE_MAX], const char *node,
                       const CpuState *state, uint32_t now)
{
    size_t length = strlen(node);
    if (!length || length > SNAPSHOT_MAX_ID) {
        return 0;
    }
    uint8_t p[SNAPSHOT_BYTES] = {VERSION, CPU_PERCENT, state->status, state->has_sample};
    if (state->has_sample) {
        put(p + 4, state->sample.cpu_hundredths, 2);
        put(p + 6, state->sample.evaluated_ms, 8);
        put(p + 14, state->sample.observed_ms, 8);
        put(p + 22, cpu_age_ms(state, now), 4);
    }
    memcpy(p + ID_OFFSET, node, length);
    size_t end = ID_OFFSET + length;
    put(p + end, crc16(p, end), 2);
    size_t used = 0;
    out[used++] = FLAG;
    for (size_t i = 0; i < end + 2; ++i) {
        if (p[i] == FLAG || p[i] == ESC) {
            out[used++] = ESC;
            out[used++] = p[i] ^ 0x20;
        } else {
            out[used++] = p[i];
        }
    }
    out[used++] = FLAG;
    return used;
}

static bool accept_frame(Receiver *rx, const char *node, uint32_t now)
{
    const uint8_t *p = rx->bytes;
    size_t length = strlen(node);
    size_t end = ID_OFFSET + length;
    if (!length || rx->used != end + 2 || get(p + end, 2) != crc16(p, end) ||
        p[0] != VERSION || p[1] != CPU_PERCENT || p[2] > FETCH_TOO_LARGE ||
        p[3] > 1 || (!p[3] && p[2] == FETCH_OK) || memcmp(p + ID_OFFSET, node, length)) {
        return false;
    }

    // A restarted display can receive a cached sample during an outage.
    CpuState cpu = rx->cpu;
    if (p[3]) {
        CpuSample sample = {.cpu_hundredths = get(p + 4, 2),
                            .evaluated_ms = get(p + 6, 8), .observed_ms = get(p + 14, 8)};
        cpu_update(&cpu, now, FETCH_OK, &sample);
        if (cpu.status != FETCH_OK) {
            return false;
        }
        uint32_t age = get(p + 22, 4);
        if (cpu.age_ms < age) {
            cpu.age_ms = age;
        }
    }
    // A rebooted sender may have no sample yet. Preserve the display's copy.
    cpu.status = p[2];
    rx->cpu = cpu;
    rx->last_frame_ms = now;
    rx->received = true;
    return true;
}

bool snapshot_feed(Receiver *rx, const char *node, uint8_t byte, uint32_t now)
{
    if (byte == FLAG) {
        bool valid = rx->active && !rx->escape && accept_frame(rx, node, now);
        rx->used = 0;
        rx->escape = false;
        rx->active = true;
        return valid;
    }
    if (!rx->active) {
        return false;
    }
    if (rx->escape) {
        byte ^= 0x20;
        rx->escape = false;
        if (byte != ESC && byte != FLAG) {
            rx->active = false;
            return false;
        }
    } else if (byte == ESC) {
        rx->escape = true;
        return false;
    }
    if (rx->used == sizeof(rx->bytes)) {
        rx->active = false;
    } else {
        rx->bytes[rx->used++] = byte;
    }
    return false;
}

bool snapshot_online(const Receiver *rx, uint32_t now)
{
    return rx->received && now - rx->last_frame_ms < UART_TIMEOUT_MS;
}
