#include "sntp.h"
#include <assert.h>
#include <string.h>

static void stamp(uint8_t *p, uint32_t seconds, uint8_t fraction)
{
    uint32_t ntp = seconds + 2208988800U;
    for (int i = 3; i >= 0; --i) {
        p[i] = (uint8_t)ntp;
        ntp >>= 8;
    }
    p[4] = fraction;
}

int main(void)
{
    uint8_t request[SNTP_BYTES];
    sntp_request(request, 1000);
    assert(request[0] == 0x23 && request[43] == 1);
    uint8_t reply[SNTP_BYTES] = {0x24, 2};
    memcpy(reply + 24, request + 40, 8);
    const uint32_t epoch = 1798729200;
    stamp(reply + 32, epoch, 128);
    stamp(reply + 40, epoch, 160);
    assert(sntp_reply(reply, sizeof(reply), request, 145) == 1798729200635ULL);
    assert(!sntp_reply(reply, 47, request, 145));
    assert(!sntp_reply(reply, 48, request, 1001));
    assert(!sntp_reply(reply, 48, request, 30));
    reply[0] = 0xe4; // Leap alarm.
    assert(!sntp_reply(reply, 48, request, 145));
    reply[0] = 0x23; // Client mode.
    assert(!sntp_reply(reply, 48, request, 145));
    reply[0] = 0x24;
    reply[1] = 0; // Kiss of death.
    assert(!sntp_reply(reply, 48, request, 145));
    reply[1] = 1;
    reply[24] ^= 1;
    assert(!sntp_reply(reply, 48, request, 145));
    reply[24] ^= 1;
    memset(reply + 32, 0, 16);
    assert(!sntp_reply(reply, 48, request, 20));
    stamp(reply + 32, 2208988800U, 0); // 2040, after NTP wraps.
    stamp(reply + 40, 2208988800U, 0);
    assert(sntp_reply(reply, 48, request, 20) == 2208988800010ULL);
}
