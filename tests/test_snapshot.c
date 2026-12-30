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

static void test_ci(void)
{
    Receiver rx = {0};
    CiSnapshot ci = {.status = FETCH_OK, .total = CI_LIMIT + 1};
    for (unsigned i = 0; i < CI_LIMIT; ++i) {
        ci.tasks[i] = (CiTask){125, 126 + i, 1, "job", "build", "hello}~"};
    }
    uint8_t wire[CI_WIRE_MAX];
    size_t n = ci_encode(wire, &ci);
    assert(n && n <= sizeof(wire));
    feed(&rx, wire, n / 2, 10);
    assert(rx.ci.status == FETCH_PENDING);
    feed(&rx, wire, n, 20);
    assert(rx.ci_received_ms == 20 && rx.ci.total == CI_LIMIT + 1);
    assert(!rx.channels[0][0].received);
    assert(!strcmp(rx.ci.tasks[CI_LIMIT - 1].activity, "hello}~"));
    assert(rx.ci.tasks[0].elapsed_s == 126 && rx.ci.tasks[0].run == 125);
    wire[30] ^= 4;
    feed(&rx, wire, n, 30);
    assert(rx.ci_received_ms == 20);
    ci.status = FETCH_NETWORK;
    assert(!ci_encode(wire, &ci));
    ci.total = 0;
    feed(&rx, wire, ci_encode(wire, &ci), 40);
    assert(rx.ci.status == FETCH_NETWORK && !rx.ci.total);
    ci.status = FETCH_OK;
    feed(&rx, wire, ci_encode(wire, &ci), 50);
    assert(rx.ci.status == FETCH_OK && !rx.ci.total && rx.ci_received_ms == 50);
}

static void test_time(void)
{
    Receiver rx = {0};
    uint8_t wire[TIME_WIRE_MAX];
    assert(!time_encode(wire, 0));
    assert(!time_encode(wire, UINT64_MAX));
    const uint64_t utc = 1798562206333ULL;
    size_t size = time_encode(wire, utc);
    assert(size && size <= sizeof(wire));
    assert(!feed(&rx, wire, size - 1, 5));
    assert(!ntp_online(&rx, 5));
    assert(!feed(&rx, wire, size, UINT32_MAX - 99));
    assert(rx.ntp_utc_ms == utc && !rx.channels[0][0].received);
    assert(ntp_online(&rx, 6399) && !ntp_online(&rx, 6400));
    wire[4] ^= 1;
    feed(&rx, wire, size, 9000);
    assert(!ntp_online(&rx, 9000));
}

int main(void)
{
    test_time();
    Receiver latest = {0};
    uint8_t run_wire[CI_RUN_WIRE_MAX];
    const CiRun run = {.number = 382, .status = CI_RUN_FAILURE};
    size_t run_size = ci_run_encode(run_wire, &run);
    assert(run_size && run_size <= sizeof(run_wire));
    assert(!feed(&latest, run_wire, run_size, 500));
    assert(latest.ci_run.number == 382 && latest.ci_run.status == CI_RUN_FAILURE);
    assert(latest.ci_run_received_ms == 500 && latest.ci_received_ms == 0);
    run_wire[3] ^= 1;
    feed(&latest, run_wire, run_size, 900);
    assert(latest.ci_run_received_ms == 500);
    test_ci();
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
