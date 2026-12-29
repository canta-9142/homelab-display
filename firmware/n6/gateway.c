#include "app_netxduo.h"
#include "nxd_dhcp_client.h"
#include "nx_web_http_client.h"
#include "gateway_config.h"
#include "prometheus.h"
#include <stdio.h>

#define FETCH_TICKS (4 * NX_IP_PERIODIC_RATE)
#define POLL_TICKS (30 * NX_IP_PERIODIC_RATE)
#define STALE_MS 90000U
_Static_assert(1000 % TX_TIMER_TICKS_PER_SECOND == 0, "Expected whole milliseconds per tick");

static NX_PACKET_POOL pool;
static NX_IP ip;
static NX_DHCP dhcp;
static NX_WEB_HTTP_CLIENT client;
static TX_THREAD worker;
static ULONG ip_stack[Nx_IP_INSTANCE_THREAD_SIZE / sizeof(ULONG)];
static ULONG arp[DEFAULT_ARP_CACHE_SIZE / sizeof(ULONG)];
static ULONG worker_stack[3072];

static FetchStatus request_error(UINT code)
{
    if (code == NX_NO_PACKET || code == NX_WEB_HTTP_TIMEOUT) {
        return FETCH_TIMEOUT;
    }
    printf("NetX error 0x%x\r\n", code);
    return code >= NX_WEB_HTTP_ERROR ? FETCH_HTTP : FETCH_NETWORK;
}

static FetchStatus receive_body(ULONG start, CpuSample *sample)
{
    static char body[PROM_BODY_LIMIT];
    size_t used = 0;
    for (;;) {
        ULONG elapsed = tx_time_get() - start;
        if (elapsed >= FETCH_TICKS) {
            return FETCH_TIMEOUT;
        }
        NX_PACKET *packet = NULL;
        UINT code = nx_web_http_client_response_body_get(&client, &packet, FETCH_TICKS - elapsed);
        if (code != NX_SUCCESS && code != NX_WEB_HTTP_GET_DONE) {
            return request_error(code);
        }
        // GET_DONE can carry the final bytes of the body.
        if (packet) {
            if (packet->nx_packet_length > sizeof(body) - used) {
                nx_packet_release(packet);
                return FETCH_TOO_LARGE;
            }
            ULONG count;
            UINT result = nx_packet_data_retrieve(packet, body + used, &count);
            nx_packet_release(packet);
            if (result != NX_SUCCESS) {
                return FETCH_NETWORK;
            }
            used += count;
        }
        if (code == NX_WEB_HTTP_GET_DONE) {
            return prom_parse(body, used, CPU_INSTANCE, sample);
        }
    }
}

static FetchStatus fetch(CpuSample *sample)
{
    NXD_ADDRESS server = {.nxd_ip_version = NX_IP_VERSION_V4, .nxd_ip_address.v4 = SERVER_IPV4};
    UINT code = nx_web_http_client_create(&client, "Prometheus", &ip, &pool, 4096);
    if (code != NX_SUCCESS) {
        return request_error(code);
    }
    ULONG start = tx_time_get();
    code = nx_web_http_client_get_start(&client, &server, SERVER_PORT, CPU_PATH, SERVER_HOST,
                                        NULL, NULL, FETCH_TICKS);
    FetchStatus status = code == NX_SUCCESS ? receive_body(start, sample) : request_error(code);
    nx_web_http_client_delete(&client);
    return status;
}

static void report(const CpuState *state, uint32_t now)
{
    printf("%s status=%s ", CPU_INSTANCE, fetch_status_name(state->status));
    if (!state->has_sample) {
        printf("no sample\r\n");
        return;
    }
    const CpuSample *s = &state->sample;
    printf("cpu=%u.%02u%% evaluated=%lu.%03lu observed=%lu.%03lu age_ms=%lu stale=%u\r\n",
           s->cpu_hundredths / 100, s->cpu_hundredths % 100,
           (ULONG)(s->evaluated_ms / 1000), (ULONG)(s->evaluated_ms % 1000),
           (ULONG)(s->observed_ms / 1000), (ULONG)(s->observed_ms % 1000),
           (ULONG)cpu_age_ms(state, now), cpu_is_stale(state, now, STALE_MS));
}

static void poll_cpu(ULONG arg)
{
    (void)arg;
    printf("N6 gateway: DHCP\r\n");
    if (nx_dhcp_start(&dhcp) != NX_SUCCESS) {
        Error_Handler();
    }
    ULONG actual, address, mask;
    while (nx_ip_status_check(&ip, NX_IP_ADDRESS_RESOLVED, &actual, POLL_TICKS) != NX_SUCCESS) {
        printf("Waiting for DHCP\r\n");
    }
    nx_ip_address_get(&ip, &address, &mask);
    PRINT_IP_ADDRESS(address);

    CpuState state = {0};
    for (;;) {
        ULONG start = tx_time_get();
        CpuSample sample;
        FetchStatus status = fetch(&sample);
        uint32_t now = tx_time_get() * (1000U / TX_TIMER_TICKS_PER_SECOND);
        cpu_update(&state, now, status, &sample);
        report(&state, now);
        ULONG elapsed = tx_time_get() - start;
        tx_thread_sleep(elapsed < POLL_TICKS ? POLL_TICKS - elapsed : 1);
    }
}

UINT MX_NetXDuo_Init(VOID *memory_ptr)
{
    // Keep DMA packet buffers in the board template's non-cacheable NetX pool.
    VOID *packets;
    nx_system_initialize();
    if (tx_byte_allocate(memory_ptr, &packets, NX_APP_PACKET_POOL_SIZE, TX_NO_WAIT) != TX_SUCCESS ||
        nx_packet_pool_create(&pool, "Packets", DEFAULT_PAYLOAD_SIZE, packets,
                              NX_APP_PACKET_POOL_SIZE) != NX_SUCCESS ||
        nx_ip_create(&ip, "Ethernet", 0, 0, &pool, nx_stm32_eth_driver, ip_stack,
                     sizeof(ip_stack), NX_APP_INSTANCE_PRIORITY) != NX_SUCCESS ||
        nx_arp_enable(&ip, arp, sizeof(arp)) != NX_SUCCESS ||
        nx_icmp_enable(&ip) != NX_SUCCESS || nx_udp_enable(&ip) != NX_SUCCESS ||
        nx_tcp_enable(&ip) != NX_SUCCESS ||
        nx_dhcp_create(&dhcp, &ip, "DHCP") != NX_SUCCESS) {
        return NX_NOT_SUCCESSFUL;
    }
    return tx_thread_create(&worker, "CPU poll", poll_cpu, 0, worker_stack, sizeof(worker_stack),
                            NX_APP_THREAD_PRIORITY + 1, NX_APP_THREAD_PRIORITY + 1,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
