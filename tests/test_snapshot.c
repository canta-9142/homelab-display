#include "snapshot.h"
#include <assert.h>
#include <string.h>

static bool feed(Receiver *rx, const uint8_t *bytes, size_t size, uint32_t tick)
{
    bool accepted = false;
    for (size_t i = 0; i < size; ++i) {
        accepted |= snapshot_feed(rx, "ryzen", bytes[i], tick);
    }
    return accepted;
}

int main(void)
{
    uint8_t wire[SNAPSHOT_WIRE_MAX];
    CpuState tx = {0};
    Receiver rx = {0};
    assert(!snapshot_online(&rx, 0));
    CpuSample sample = {.cpu_hundredths = 126, .evaluated_ms = 1798562206333ULL,
                        .observed_ms = 1798562188404ULL};
    cpu_update(&tx, 0, FETCH_OK, &sample);
    size_t n = snapshot_encode(wire, "ryzen", &tx, 2000);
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
        assert(startup.cpu.sample.cpu_hundredths == 126);
    }
    assert(feed(&rx, wire, n, UINT32_MAX - 99));
    assert(rx.cpu.sample.observed_ms == sample.observed_ms);
    assert(cpu_age_ms(&rx.cpu, 0) == 20029);
    assert(snapshot_online(&rx, 6399) && !snapshot_online(&rx, 6400));
    wire[10] ^= 4;
    assert(!feed(&rx, wire, n, 6400));
    assert(!snapshot_online(&rx, 6400));
    memset(wire, 'x', sizeof(wire));
    assert(!feed(&rx, wire, sizeof(wire), 6500));
    n = snapshot_encode(wire, "unknown", &tx, 2000);
    assert(!feed(&rx, wire, n, 6600));
    cpu_update(&tx, 100000, FETCH_TIMEOUT, NULL);
    n = snapshot_encode(wire, "ryzen", &tx, 100000);
    Receiver fresh = {0};
    assert(feed(&fresh, wire, n, 0));
    assert(fresh.cpu.status == FETCH_TIMEOUT && cpu_is_stale(&fresh.cpu, 0, CPU_STALE_MS));
    assert(feed(&rx, wire, n, 7000) && snapshot_online(&rx, 7000));
    n = snapshot_encode(wire, "ryzen", &(CpuState){0}, 0);
    assert(feed(&rx, wire, n, 8000));
    assert(rx.cpu.status == FETCH_PENDING && rx.cpu.sample.cpu_hundredths == 126);
    sample.cpu_hundredths = 0;
    sample.observed_ms = sample.evaluated_ms;
    cpu_update(&tx, 130000, FETCH_OK, &sample);
    n = snapshot_encode(wire, "ryzen", &tx, 130000);
    assert(feed(&rx, wire, n, 9000));
    assert(rx.cpu.has_sample && rx.cpu.sample.cpu_hundredths == 0);
    assert(!cpu_is_stale(&rx.cpu, 9000, CPU_STALE_MS));
    assert(!feed(&rx, expected, sizeof(expected), 10000));
    assert(rx.cpu.sample.cpu_hundredths == 0 && rx.last_frame_ms == 9000);

    char id[SNAPSHOT_MAX_ID + 2];
    memset(id, 'a', sizeof(id));
    id[sizeof(id) - 1] = 0;
    assert(!snapshot_encode(wire, id, &tx, 0));
    assert(!snapshot_encode(wire, "", &tx, 0));
    assert(snapshot_encode(wire, id + 1, &tx, 0) <= sizeof(wire));
}
