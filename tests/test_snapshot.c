#include "snapshot.h"
#include <assert.h>
#include <string.h>

static bool feed(Receiver *rx, const uint8_t *bytes, size_t size, uint32_t tick)
{
    bool accepted = false;
    for (size_t i = 0; i < size; ++i) {
        accepted |= snapshot_feed(rx, bytes[i], tick) != NULL;
    }
    return accepted;
}

int main(void)
{
    uint8_t wire[SNAPSHOT_WIRE_MAX];
    MetricState tx = {0};
    Receiver rx = {0};
    assert(!snapshot_online(&rx.channels[0][0], 0));
    MetricSample sample = {.hundredths = 126, .evaluated_ms = 1798562206333ULL,
                        .observed_ms = 1798562188404ULL};
    metric_update(&tx, 0, FETCH_OK, &sample);
    size_t n = snapshot_encode(wire, "ryzen", METRIC_CPU, &tx, 2000);
    // Independent vector (little endian, CRC-16/CCITT-FALSE); both escaped bytes occur.
    const uint8_t expected[] = {
        0x7e, 1, 1, 1, 1, 0x7d, 0x5e, 0, 0x7d, 0x5d, 0x52, 0xa9, 0xc2, 0xa2, 1, 0, 0,
        0x74, 0x0c, 0xa9, 0xc2, 0xa2, 1, 0, 0, 0xd9, 0x4d, 0, 0,
        'r', 'y', 'z', 'e', 'n', 0xad, 0x35, 0x7e
    };
    assert(n == sizeof(expected) && !memcmp(wire, expected, n));
    for (size_t cut = 1; cut < n; ++cut) {
        Receiver startup = {0};
        assert(!feed(&startup, wire + cut, n - cut, 1));
        assert(!feed(&startup, wire, cut, 2));
        assert(feed(&startup, wire, n, 3));
        assert(startup.channels[0][0].state.sample.hundredths == 126);
    }
    assert(feed(&rx, wire, n, UINT32_MAX - 99));
    assert(rx.channels[0][0].state.sample.observed_ms == sample.observed_ms);
    assert(metric_age_ms(&rx.channels[0][0].state, 0) == 20029);
    assert(snapshot_online(&rx.channels[0][0], 6399) && !snapshot_online(&rx.channels[0][0], 6400));
    wire[10] ^= 4;
    assert(!feed(&rx, wire, n, 6400));
    assert(!snapshot_online(&rx.channels[0][0], 6400));
    memset(wire, 'x', sizeof(wire));
    assert(!feed(&rx, wire, sizeof(wire), 6500));
    n = snapshot_encode(wire, "unknown", METRIC_CPU, &tx, 2000);
    assert(!feed(&rx, wire, n, 6600));
    metric_update(&tx, 100000, FETCH_TIMEOUT, NULL);
    n = snapshot_encode(wire, "ryzen", METRIC_CPU, &tx, 100000);
    Receiver fresh = {0};
    assert(feed(&fresh, wire, n, 0));
    assert(fresh.channels[0][0].state.status == FETCH_TIMEOUT && metric_is_stale(&fresh.channels[0][0].state, 0, METRIC_STALE_MS));
    assert(feed(&rx, wire, n, 7000) && snapshot_online(&rx.channels[0][0], 7000));
    n = snapshot_encode(wire, "ryzen", METRIC_CPU, &(MetricState){0}, 0);
    assert(feed(&rx, wire, n, 8000));
    assert(rx.channels[0][0].state.status == FETCH_PENDING && rx.channels[0][0].state.sample.hundredths == 126);
    sample.hundredths = 0;
    sample.observed_ms = sample.evaluated_ms;
    metric_update(&tx, 130000, FETCH_OK, &sample);
    n = snapshot_encode(wire, "ryzen", METRIC_CPU, &tx, 130000);
    assert(feed(&rx, wire, n, 9000));
    assert(rx.channels[0][0].state.has_sample && rx.channels[0][0].state.sample.hundredths == 0);
    assert(!metric_is_stale(&rx.channels[0][0].state, 9000, METRIC_STALE_MS));
    assert(!feed(&rx, expected, sizeof(expected), 10000));
    assert(rx.channels[0][0].state.sample.hundredths == 0 && rx.channels[0][0].last_frame_ms == 9000);

    n = snapshot_encode(wire, "rock3b", METRIC_MEMORY, &tx, 130000);
    assert(feed(&rx, wire, n, 12000));
    assert(rx.channels[1][METRIC_MEMORY].received && !rx.channels[1][METRIC_CPU].received);
    assert(rx.channels[0][METRIC_CPU].last_frame_ms == 9000);

    char id[SNAPSHOT_MAX_ID + 2];
    memset(id, 'a', sizeof(id));
    id[sizeof(id) - 1] = 0;
    assert(!snapshot_encode(wire, id, METRIC_CPU, &tx, 0));
    assert(!snapshot_encode(wire, "", METRIC_CPU, &tx, 0));
    assert(snapshot_encode(wire, id + 1, METRIC_CPU, &tx, 0) <= sizeof(wire));
}
