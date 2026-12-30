#include "app_netxduo.h"
#include "nxd_dhcp_client.h"
#include "nx_web_http_client.h"
#include "gateway_config.h"
#include "prometheus.h"
#include "snapshot.h"
#include "sntp.h"
#include <stdio.h>
#include <string.h>

#define FETCH_TICKS (4 * NX_IP_PERIODIC_RATE)
#define POLL_TICKS (30 * NX_IP_PERIODIC_RATE)
#define HTTP_POOL_SIZE (3 * (DEFAULT_PAYLOAD_SIZE + sizeof(NX_PACKET)))
_Static_assert(1000 % TX_TIMER_TICKS_PER_SECOND == 0, "Expected whole milliseconds per tick");

static NX_PACKET_POOL pool;
static NX_PACKET_POOL http_pool;
static NX_IP ip;
static NX_DHCP dhcp;
static NX_WEB_HTTP_CLIENT client;
static TX_THREAD worker;
static ULONG ip_stack[Nx_IP_INSTANCE_THREAD_SIZE / sizeof(ULONG)];
static ULONG arp[DEFAULT_ARP_CACHE_SIZE / sizeof(ULONG)];
static ULONG worker_stack[3072];
static TX_THREAD sender;
static ULONG sender_stack[1536];
static TX_MUTEX lock;
static char body[CI_BODY_LIMIT];
#ifdef CI_PATH
static CiSnapshot latest_ci;
static bool ci_pending;
static ULONG ci_tick;
static CiRun pending_run;
#endif
static MetricState states[NODE_COUNT][METRIC_COUNT];

static uint32_t now_ms(void)
{
    return tx_time_get() * (1000U / TX_TIMER_TICKS_PER_SECOND);
}

#ifdef NTP_IPV4
#define NTP_INTERVAL_MS (15U * 60 * 1000)
#define NTP_RETRY_MS (2U * 60 * 1000)
static uint64_t ntp_utc;
static uint32_t ntp_tick;

static uint64_t query_ntp(NX_UDP_SOCKET *socket, uint32_t *at)
{
    uint8_t request[SNTP_BYTES], reply[SNTP_BYTES];
    NX_PACKET *packet;
    if (nx_packet_allocate(&pool, &packet, NX_UDP_PACKET, NX_NO_WAIT) != NX_SUCCESS) return 0;
    uint32_t start = now_ms();
    sntp_request(request, start);
    if (nx_packet_data_append(packet, request, sizeof(request), &pool, NX_NO_WAIT) != NX_SUCCESS ||
        nx_udp_socket_send(socket, packet, NTP_IPV4, 123) != NX_SUCCESS) {
        nx_packet_release(packet);
        return 0;
    }

    if (nx_udp_socket_receive(socket, &packet, NX_IP_PERIODIC_RATE) != NX_SUCCESS) return 0;
    *at = now_ms();
    ULONG address, size;
    UINT port;
    uint64_t utc = 0;
    if (packet->nx_packet_length == sizeof(reply) &&
        nx_udp_source_extract(packet, &address, &port) == NX_SUCCESS &&
        address == NTP_IPV4 && port == 123 &&
        nx_packet_data_retrieve(packet, reply, &size) == NX_SUCCESS) {
        utc = sntp_reply(reply, size, request, *at - start);
    }
    nx_packet_release(packet);
    return utc;
}

static void poll_ntp(void)
{
    static uint32_t last, interval;
    if (now_ms() - last < interval) return;
    last = now_ms();
    NX_UDP_SOCKET socket;
    uint32_t at = 0;
    uint64_t utc = 0;
    if (nx_udp_socket_create(&ip, &socket, "NTP", NX_IP_NORMAL, NX_DONT_FRAGMENT,
                             NX_IP_TIME_TO_LIVE, 1) == NX_SUCCESS) {
        if (nx_udp_socket_bind(&socket, NX_ANY_PORT, NX_NO_WAIT) == NX_SUCCESS) {
            utc = query_ntp(&socket, &at);
            nx_udp_socket_unbind(&socket);
        }
        nx_udp_socket_delete(&socket);
    }
    interval = utc ? NTP_INTERVAL_MS : NTP_RETRY_MS;
    tx_mutex_get(&lock, TX_WAIT_FOREVER);
    ntp_utc = utc;
    ntp_tick = at;
    tx_mutex_put(&lock);
    if (utc) printf("NTP UTC %lu.%03lu\r\n", (ULONG)(utc / 1000), (ULONG)(utc % 1000));
    else printf("NTP unavailable, using Prometheus\r\n");
}
#endif

// Keep sending the cached reading even while DHCP or HTTP is blocked.
static void send_snapshots(ULONG arg)
{
    (void)arg;
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_USART3_CLK_ENABLE();
    HAL_RIF_RISC_SetSlaveSecureAttributes(RIF_RISC_PERIPH_INDEX_USART3,
                                          RIF_ATTRIBUTE_SEC | RIF_ATTRIBUTE_PRIV);
    HAL_GPIO_ConfigPinAttributes(GPIOD, GPIO_PIN_8, GPIO_PIN_SEC | GPIO_PIN_NPRIV);
    GPIO_InitTypeDef tx = {.Pin = GPIO_PIN_8, .Mode = GPIO_MODE_AF_PP,
                           .Alternate = GPIO_AF7_USART3};
    HAL_GPIO_Init(GPIOD, &tx);
    UART_HandleTypeDef uart = {
        .Instance = USART3,
        .Init = {.BaudRate = 115200, .WordLength = UART_WORDLENGTH_8B,
                 .StopBits = UART_STOPBITS_1, .Parity = UART_PARITY_NONE,
                 .Mode = UART_MODE_TX, .OverSampling = UART_OVERSAMPLING_16,
                 .ClockPrescaler = UART_PRESCALER_DIV1}
    };
    if (HAL_UART_Init(&uart) != HAL_OK) {
        printf("USART3 init failed\r\n");
        return;
    }
    for (;;) {
        tx_mutex_get(&lock, TX_WAIT_FOREVER);
        MetricState copy[NODE_COUNT][METRIC_COUNT];
        memcpy(copy, states, sizeof(copy));
#ifdef NTP_IPV4
        // Expire the estimate even if DHCP never returns after a link failure.
        uint32_t age = now_ms() - ntp_tick;
        if (age > NTP_INTERVAL_MS + 10000) ntp_utc = 0;
        uint64_t utc = ntp_utc ? ntp_utc + age : 0;
#endif
#ifdef CI_PATH
        CiRun run = pending_run;
        pending_run.number = 0;
        static CiSnapshot ci;
        bool send_ci = ci_pending;
        if (send_ci) {
            ci = latest_ci;
            ci_pending = false;
            unsigned wait_s = (tx_time_get() - ci_tick) / TX_TIMER_TICKS_PER_SECOND;
            for (unsigned i = 0; i < ci_count(&ci); ++i) ci.tasks[i].elapsed_s += wait_s;
        }
#endif
        tx_mutex_put(&lock);
#ifdef NTP_IPV4
        if (utc) {
            uint8_t bytes[TIME_WIRE_MAX];
            size_t len = time_encode(bytes, utc);
            if (!len || HAL_UART_Transmit(&uart, bytes, len, 100) != HAL_OK)
                printf("Time send failed\r\n");
        }
#endif
        uint32_t now = now_ms();
        for (unsigned n = 0; n < NODE_COUNT; ++n) {
            for (unsigned m = 0; m < METRIC_COUNT; ++m) {
                uint8_t bytes[SNAPSHOT_WIRE_MAX];
                size_t len = snapshot_encode(bytes, nodes[n].id, m, &copy[n][m], now);
                if (!len || HAL_UART_Transmit(&uart, bytes, len, 100) != HAL_OK) {
                    printf("USART3 send failed\r\n");
                }
            }
        }
#ifdef CI_PATH
        if (run.number) {
            uint8_t bytes[CI_RUN_WIRE_MAX];
            size_t len = ci_run_encode(bytes, &run);
            if (!len || HAL_UART_Transmit(&uart, bytes, len, 100) != HAL_OK) {
                printf("CI run send failed\r\n");
            }
        }
        if (send_ci) {
            static uint8_t bytes[CI_WIRE_MAX];
            size_t len = ci_encode(bytes, &ci);
            if (!len || HAL_UART_Transmit(&uart, bytes, len, 500) != HAL_OK) {
                printf("CI send failed\r\n");
            }
        }
#endif
        tx_thread_sleep(2 * TX_TIMER_TICKS_PER_SECOND);
    }
}

static FetchStatus request_error(UINT code)
{
    if (code == NX_NO_PACKET || code == NX_WEB_HTTP_TIMEOUT) {
        return FETCH_TIMEOUT;
    }
    printf("NetX error 0x%x\r\n", code);
    return code >= NX_WEB_HTTP_ERROR ? FETCH_HTTP : FETCH_NETWORK;
}

static FetchStatus receive_body(ULONG start, size_t limit, size_t *size)
{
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
            if (packet->nx_packet_length > limit - used) {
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
            *size = used;
            return FETCH_OK;
        }
    }
}

static FetchStatus fetch(char *path, size_t limit, size_t *size)
{
    NXD_ADDRESS server = {.nxd_ip_version = NX_IP_VERSION_V4, .nxd_ip_address.v4 = SERVER_IPV4};
    // NetX checks the first free packet during client creation. Only this thread
    // allocates from http_pool, so Ethernet RX cannot take the last one here.
    ULONG available;
    if (nx_packet_pool_info_get(&http_pool, NULL, &available, NULL, NULL, NULL) != NX_SUCCESS ||
        !available) {
        return FETCH_NETWORK;
    }
    UINT code = nx_web_http_client_create(&client, "Prometheus", &ip, &http_pool, 4096);
    if (code != NX_SUCCESS) {
        return request_error(code);
    }
    ULONG start = tx_time_get();
    code = nx_web_http_client_get_start(&client, &server, SERVER_PORT, path, SERVER_HOST,
                                        NULL, NULL, FETCH_TICKS);
    FetchStatus status = code == NX_SUCCESS ? receive_body(start, limit, size) : request_error(code);
    nx_web_http_client_delete(&client);
    if (status == FETCH_TIMEOUT || status == FETCH_NETWORK) {
        // The VIP may have moved to another node. Resolve its MAC on the next poll.
        nx_arp_entry_delete(&ip, SERVER_IPV4);
    }
    return status;
}

static void publish(FetchStatus status, const Readings *readings)
{
    uint32_t now = now_ms();
    tx_mutex_get(&lock, TX_WAIT_FOREVER);
#ifdef CI_PATH
    if (!readings) {
        latest_ci = (CiSnapshot){.status = status};
        ci_pending = true;
        ci_tick = tx_time_get();
    }
#endif
    for (unsigned n = 0; n < NODE_COUNT; ++n) {
        for (unsigned m = 0; m < METRIC_COUNT; ++m) {
            const Result *item = status == FETCH_OK ? &readings->items[n][m] : NULL;
            metric_update(&states[n][m], now, item ? item->status : status,
                          item ? &item->sample : NULL);
        }
    }
    tx_mutex_put(&lock);
    for (unsigned n = 0; n < NODE_COUNT; ++n) {
        printf("%s", nodes[n].id);
        for (unsigned m = 0; m < METRIC_COUNT; ++m) {
            const MetricState *s = &states[n][m];
            printf(" %s=%s", m == METRIC_CPU ? "cpu" : "mem", fetch_status_name(s->status));
            if (s->has_sample) {
                printf(" %u.%02u%% age=%lu", s->sample.hundredths / 100,
                       s->sample.hundredths % 100, (ULONG)metric_age_ms(s, now));
            }
        }
        printf("\r\n");
    }
}

static void poll_metrics(ULONG arg)
{
    (void)arg;
    printf("N6 gateway: DHCP\r\n");
    ULONG actual, address, mask, last_poll = 0;
#ifdef CI_PATH
    ULONG last_ci = 0, last_run = 0;
#endif
    bool dhcp_started = false, connected = false, down = false;
    for (;;) {
        if (nx_ip_interface_status_check(&ip, 0, NX_IP_LINK_ENABLED, &actual,
                                         NX_IP_PERIODIC_RATE / 2) != NX_SUCCESS) {
            if (!down) {
                publish(FETCH_NETWORK, NULL);
                down = true;
                connected = false;
                if (dhcp_started) {
                    nx_dhcp_stop(&dhcp);
                    nx_dhcp_reinitialize(&dhcp);
                    dhcp_started = false;
                }
                nx_ip_driver_direct_command(&ip, NX_LINK_DISABLE, &actual);
            }
        } else {
            if (down) {
                nx_ip_driver_direct_command(&ip, NX_LINK_ENABLE, &actual);
                down = false;
            }
            if (!dhcp_started) {
                dhcp_started = nx_dhcp_start(&dhcp) == NX_SUCCESS;
            }
            if (dhcp_started && nx_ip_address_get(&ip, &address, &mask) == NX_SUCCESS && address) {
#ifdef NTP_IPV4
                poll_ntp();
#endif
                if (!connected || tx_time_get() - last_poll >= POLL_TICKS) {
                    if (!connected) {
                        PRINT_IP_ADDRESS(address);
                    }
                    last_poll = tx_time_get();
                    Readings readings = {0};
                    size_t size;
                    FetchStatus status = fetch(NODES_PATH, PROM_BODY_LIMIT, &size);
                    if (status == FETCH_OK) status = prom_parse(body, size, &readings);
                    publish(status, &readings);
                }
#ifdef CI_PATH
                if (!connected || tx_time_get() - last_ci >= 5 * NX_IP_PERIODIC_RATE) {
                    last_ci = tx_time_get();
                    CiSnapshot ci = {0};
                    size_t size;
                    FetchStatus status = fetch(CI_PATH, CI_BODY_LIMIT, &size);
                    if (status == FETCH_OK) status = prom_parse_ci(body, size, &ci);
                    ci.status = status;
                    tx_mutex_get(&lock, TX_WAIT_FOREVER);
                    latest_ci = ci;
                    ci_tick = tx_time_get();
                    ci_pending = true;
                    tx_mutex_put(&lock);
                    printf("CI %s active=%u\r\n", fetch_status_name(status), ci.total);
                }
                if (!connected || tx_time_get() - last_run >= 15 * NX_IP_PERIODIC_RATE) {
                    last_run = tx_time_get();
                    CiRun run = {0};
                    size_t size;
                    FetchStatus status = fetch(CI_RUN_PATH, CI_BODY_LIMIT, &size);
                    if (status == FETCH_OK) status = forgejo_parse_latest_run(body, size, &run);
                    if (status == FETCH_OK) {
                        tx_mutex_get(&lock, TX_WAIT_FOREVER);
                        pending_run = run;
                        tx_mutex_put(&lock);
                    } else {
                        printf("CI latest fetch: %s\r\n", fetch_status_name(status));
                    }
                }
#endif
                connected = true;
            } else {
                if (connected) {
                    publish(FETCH_NETWORK, NULL);
                }
                connected = false;
            }
        }
        tx_thread_sleep(NX_IP_PERIODIC_RATE);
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
        tx_byte_allocate(memory_ptr, &packets, HTTP_POOL_SIZE, TX_NO_WAIT) != TX_SUCCESS ||
        nx_packet_pool_create(&http_pool, "HTTP", DEFAULT_PAYLOAD_SIZE, packets,
                              HTTP_POOL_SIZE) != NX_SUCCESS ||
        nx_ip_create(&ip, "Ethernet", 0, 0, &pool, nx_stm32_eth_driver, ip_stack,
                     sizeof(ip_stack), NX_APP_INSTANCE_PRIORITY) != NX_SUCCESS ||
        nx_arp_enable(&ip, arp, sizeof(arp)) != NX_SUCCESS ||
        nx_icmp_enable(&ip) != NX_SUCCESS || nx_udp_enable(&ip) != NX_SUCCESS ||
        nx_tcp_enable(&ip) != NX_SUCCESS ||
        nx_dhcp_create(&dhcp, &ip, "DHCP") != NX_SUCCESS ||
        tx_mutex_create(&lock, "Metrics", TX_INHERIT) != TX_SUCCESS ||
        tx_thread_create(&sender, "UART", send_snapshots, 0, sender_stack, sizeof(sender_stack),
                         NX_APP_THREAD_PRIORITY, NX_APP_THREAD_PRIORITY,
                         TX_NO_TIME_SLICE, TX_AUTO_START) != TX_SUCCESS) {
        return NX_NOT_SUCCESSFUL;
    }
    return tx_thread_create(&worker, "Metrics poll", poll_metrics, 0, worker_stack, sizeof(worker_stack),
                            NX_APP_THREAD_PRIORITY + 1, NX_APP_THREAD_PRIORITY + 1,
                            TX_NO_TIME_SLICE, TX_AUTO_START);
}
