#include "snapshot.h"
#include <string.h>

// Version 1, CPU and memory in hundredths of one percent. All integers are little endian.
// A flag on each end allows a fresh packet to follow a truncated one.
enum { FLAG = 0x7e, ESC = 0x7d, VERSION = 1, CPU_PERCENT = 1, MEMORY_PERCENT = 2, CI = 3, NTP_TIME = 4, CI_RUN = 5, ID_OFFSET = 26 };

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

static size_t frame_encode(uint8_t *out, uint8_t *p, size_t end)
{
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

size_t snapshot_encode(uint8_t out[SNAPSHOT_WIRE_MAX], const char *node, Metric metric,
                       const MetricState *state, uint32_t now)
{
    size_t length = strlen(node);
    if (!length || length > SNAPSHOT_MAX_ID || (unsigned)metric >= METRIC_COUNT) {
        return 0;
    }
    uint8_t p[SNAPSHOT_BYTES] = {VERSION, metric == METRIC_CPU ? CPU_PERCENT : MEMORY_PERCENT, state->status, state->has_sample};
    if (state->has_sample) {
        put(p + 4, state->sample.hundredths, 2);
        put(p + 6, state->sample.evaluated_ms, 8);
        put(p + 14, state->sample.observed_ms, 8);
        put(p + 22, metric_age_ms(state, now), 4);
    }
    memcpy(p + ID_OFFSET, node, length);
    size_t end = ID_OFFSET + length;
    return frame_encode(out, p, end);
}

size_t time_encode(uint8_t out[TIME_WIRE_MAX], uint64_t utc_ms)
{
    if (!valid_utc_ms(utc_ms)) return 0;
    uint8_t p[TIME_BYTES] = {VERSION, NTP_TIME, FETCH_OK};
    put(p + 3, utc_ms, 8);
    return frame_encode(out, p, TIME_BYTES - 2);
}

size_t ci_run_encode(uint8_t out[CI_RUN_WIRE_MAX], const CiRun *run)
{
    if (!run->number || (unsigned)run->status > CI_RUN_BLOCKED) return 0;
    uint8_t p[CI_RUN_BYTES] = {VERSION, CI_RUN, run->status};
    put(p + 3, run->number, 4);
    return frame_encode(out, p, CI_RUN_BYTES - 2);
}

// A single CRC covers the total and all visible tasks. Never mix two polls.
size_t ci_encode(uint8_t out[CI_WIRE_MAX], const CiSnapshot *ci)
{
    if ((unsigned)ci->status > FETCH_TOO_LARGE || (ci->status != FETCH_OK && ci->total)) {
        return 0;
    }
    uint8_t p[CI_BYTES] = {VERSION, CI, ci->status};
    put(p + 3, ci->total, 2);
    size_t end = 5;
    for (unsigned i = 0; i < ci_count(ci); ++i) {
        const CiTask *t = &ci->tasks[i];
        put(p + end, t->run, 4);
        put(p + end + 4, t->elapsed_s, 4);
        put(p + end + 8, t->attempt, 2);
        end += 10;
        memcpy(p + end, t->job, sizeof(t->job));
        end += sizeof(t->job);
        memcpy(p + end, t->kind, sizeof(t->kind));
        end += sizeof(t->kind);
        memcpy(p + end, t->activity, sizeof(t->activity));
        end += sizeof(t->activity);
    }
    return frame_encode(out, p, end);
}

static void accept_ci(Receiver *rx, size_t end, uint32_t now)
{
    const uint8_t *p = rx->bytes;
    if (end < 5) return;
    CiSnapshot ci = {.status = p[2], .total = get(p + 3, 2)};
    if (end != 5 + ci_count(&ci) * CI_TASK_BYTES || (ci.status != FETCH_OK && ci.total)) return;
    p += 5;
    for (unsigned i = 0; i < ci_count(&ci); ++i) {
        CiTask *t = &ci.tasks[i];
        t->run = get(p, 4);
        t->elapsed_s = get(p + 4, 4);
        t->attempt = get(p + 8, 2);
        p += 10;
        memcpy(t->job, p, sizeof(t->job));
        p += sizeof(t->job);
        memcpy(t->kind, p, sizeof(t->kind));
        p += sizeof(t->kind);
        memcpy(t->activity, p, sizeof(t->activity));
        p += sizeof(t->activity);
        if (t->job[sizeof(t->job) - 1] || t->kind[sizeof(t->kind) - 1] ||
            t->activity[sizeof(t->activity) - 1]) return;
    }
    rx->ci = ci;
    rx->ci_received_ms = now;
}

static Channel *accept_frame(Receiver *rx, uint32_t now)
{
    const uint8_t *p = rx->bytes;
    if (rx->used < 5) return NULL;
    size_t end = rx->used - 2;
    if (get(p + end, 2) != crc16(p, end) || p[0] != VERSION) {
        return NULL;
    }
    if (p[1] == CI_RUN) {
        if (rx->used != CI_RUN_BYTES || p[2] > CI_RUN_BLOCKED) return NULL;
        uint32_t number = get(p + 3, 4);
        if (number) {
            rx->ci_run = (CiRun){.number = number, .status = p[2]};
            rx->ci_run_received_ms = now;
        }
        return NULL;
    }
    if (p[2] > FETCH_TOO_LARGE) return NULL;
    if (p[1] == NTP_TIME) {
        if (rx->used != TIME_BYTES || p[2] != FETCH_OK) return NULL;
        uint64_t utc_ms = get(p + 3, 8);
        if (valid_utc_ms(utc_ms)) {
            rx->ntp_utc_ms = utc_ms;
            rx->ntp_received_ms = now;
        }
        return NULL;
    }
    if (p[1] == CI) {
        accept_ci(rx, end, now);
        return NULL;
    }
    if (end <= ID_OFFSET || rx->used > SNAPSHOT_BYTES ||
        (p[1] != CPU_PERCENT && p[1] != MEMORY_PERCENT) ||
        p[3] > 1 || (!p[3] && p[2] == FETCH_OK)) {
        return NULL;
    }
    unsigned node = 0;
    size_t length = end - ID_OFFSET;
    while (node < NODE_COUNT && (strlen(nodes[node].id) != length ||
           memcmp(p + ID_OFFSET, nodes[node].id, length))) {
        ++node;
    }
    if (node == NODE_COUNT) {
        return NULL;
    }
    Metric metric = p[1] == CPU_PERCENT ? METRIC_CPU : METRIC_MEMORY;
    Channel *channel = &rx->channels[node][metric];

    // A restarted display can receive a cached sample during an outage.
    MetricState reading = channel->state;
    if (p[3]) {
        MetricSample sample = {.hundredths = get(p + 4, 2),
                            .evaluated_ms = get(p + 6, 8), .observed_ms = get(p + 14, 8)};
        metric_update(&reading, now, FETCH_OK, &sample);
        if (reading.status != FETCH_OK) {
            return NULL;
        }
        uint32_t age = get(p + 22, 4);
        if (reading.age_ms < age) {
            reading.age_ms = age;
        }
    }
    // A rebooted sender may have no sample yet. Preserve the display's copy.
    reading.status = p[2];
    channel->state = reading;
    channel->last_frame_ms = now;
    channel->received = true;
    return channel;
}

Channel *snapshot_feed(Receiver *rx, uint8_t byte, uint32_t now)
{
    if (byte == FLAG) {
        Channel *valid = rx->active && !rx->escape ? accept_frame(rx, now) : NULL;
        rx->used = 0;
        rx->escape = false;
        rx->active = true;
        return valid;
    }
    if (!rx->active) {
        return NULL;
    }
    if (rx->escape) {
        byte ^= 0x20;
        rx->escape = false;
        if (byte != ESC && byte != FLAG) {
            rx->active = false;
            return NULL;
        }
    } else if (byte == ESC) {
        rx->escape = true;
        return NULL;
    }
    if (rx->used == sizeof(rx->bytes)) {
        rx->active = false;
    } else {
        rx->bytes[rx->used++] = byte;
    }
    return NULL;
}

bool snapshot_online(const Channel *channel, uint32_t now)
{
    return channel->received && now - channel->last_frame_ms < UART_TIMEOUT_MS;
}
