#include "sntp.h"
#include "telemetry.h"
#include <string.h>

static uint32_t read_word(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint64_t unix_ms(const uint8_t *p)
{
    // Unsigned subtraction also unfolds the 2036 NTP era rollover up to 2106.
    uint32_t seconds = read_word(p) - 2208988800U;
    return seconds * 1000ULL + ((read_word(p + 4) * 1000ULL) >> 32);
}

void sntp_request(uint8_t packet[SNTP_BYTES], uint32_t tick_ms)
{
    memset(packet, 0, SNTP_BYTES);
    packet[0] = 0x23; // NTPv4 client
    // Before synchronization use uptime as the transmit timestamp. The
    // server copies it into the originate field of this particular reply.
    uint64_t stamp = ((uint64_t)tick_ms << 32) / 1000 + 1;
    for (int i = 47; i >= 40; --i) {
        packet[i] = (uint8_t)stamp;
        stamp >>= 8;
    }
}

uint64_t sntp_reply(const uint8_t *packet, size_t size, const uint8_t request[SNTP_BYTES],
                    uint32_t round_trip_ms)
{
    if (size != SNTP_BYTES || round_trip_ms > 1000 ||
        (packet[0] >> 6) == 3 || (packet[0] & 0x3f) != 0x24 ||
        !packet[1] || packet[1] > 15 || memcmp(packet + 24, request + 40, 8)) return 0;

    uint64_t received = unix_ms(packet + 32);
    uint64_t sent = unix_ms(packet + 40);
    if (!valid_utc_ms(received) || !valid_utc_ms(sent) || received > sent ||
        (!read_word(packet + 32) && !read_word(packet + 36)) ||
        (!read_word(packet + 40) && !read_word(packet + 44))) return 0;
    uint64_t processing = sent - received;
    // ThreadX measures the round trip in whole ticks.
    if (processing > round_trip_ms + 10) return 0;
    return sent + (processing < round_trip_ms ? (round_trip_ms - processing) / 2 : 0);
}
