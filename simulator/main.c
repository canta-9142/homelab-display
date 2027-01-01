#include "dashboard.h"
#include <SDL.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static uint16_t pixels[SCREEN_HEIGHT][SCREEN_WIDTH];
static SDL_Surface *frame;
static SDL_Window *window;
static lv_indev_t *pointer;
static lv_point_t position;
static bool pressed;

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *data)
{
    (void)area;
    (void)data;
    if (window && lv_display_flush_is_last(display)) {
        SDL_BlitSurface(frame, NULL, SDL_GetWindowSurface(window), NULL);
        SDL_UpdateWindowSurface(window);
    }
    lv_display_flush_ready(display);
}

static void read_pointer(lv_indev_t *device, lv_indev_data_t *data)
{
    (void)device;
    data->point = position;
    data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void click(int x, int y, bool down)
{
    position = (lv_point_t){x, y};
    pressed = down;
    lv_indev_read(pointer);
}

static void tap(int x, int y)
{
    click(x, y, true);
    click(x, y, false);
    lv_refr_now(NULL);
}

static uint32_t simulated_ms;

static uint32_t simulated_tick(void)
{
    return simulated_ms;
}

static void advance(uint32_t ms)
{
    simulated_ms += ms;
    lv_timer_handler();
    lv_refr_now(NULL);
}

static int snapshots(void)
{
    advance(0);
    if (dashboard_selection() != CLOCK_VIEW || SDL_SaveBMP(frame, "clock.bmp")) return 1;
    static uint16_t before[SCREEN_HEIGHT][SCREEN_WIDTH];
    memcpy(before, pixels, sizeof(before));
    advance(1120);
    if (SDL_SaveBMP(frame, "clock-fall.bmp")) return 1;
    advance(70);
    if (SDL_SaveBMP(frame, "clock-land.bmp")) return 1;
    advance(130);
    if (SDL_SaveBMP(frame, "midnight.bmp")) return 1;
    // All six tiles should have settled on identical zeros after New Year.
    for (int y = 124; y < 324; ++y) {
        const int positions[] = {140, 288, 404, 552, 668};
        for (int i = 0; i < 5; ++i)
            if (memcmp(&pixels[y][24], &pixels[y][positions[i]], 108 * sizeof(uint16_t))) return 1;
    }
    if (!memcmp(pixels, before, sizeof(before))) return 1;
    memcpy(before, pixels, sizeof(before));
    advance(800);
    // The next second only turns the rightmost plate.
    if (!memcmp(pixels, before, sizeof(before))) return 1;
    for (int y = 0; y < SCREEN_HEIGHT; ++y) {
        if (memcmp(pixels[y], before[y], 668 * sizeof(uint16_t))) return 1;
    }
    tap(680, 430);
    if (dashboard_selection() != CI_VIEW) return 1;
    advance(59990);
    if (dashboard_selection() != CI_VIEW) return 1;
    tap(100, 447);
    advance(100);
    if (dashboard_selection() != OVERVIEW) return 1;
    tap(126, 150);
    if (dashboard_selection() != 0) return 1;
    advance(60000);
    if (dashboard_selection() != CLOCK_VIEW) return 1;
    tap(100, 430);
    if (dashboard_selection() != OVERVIEW) return 1;

    const char *ci_files[] = {"ci.bmp", "idle.bmp", "ci-stale.bmp"};
    const char *files[] = {"normal.bmp", "missing.bmp", "stale.bmp"};
    for (unsigned i = 0; i < 3; ++i) {
        lv_refr_now(NULL);
        click(560 + 86 * i, 35, true);
        click(560 + 86 * i, 35, false);
        lv_refr_now(NULL);
        if (demo_current() != i || SDL_SaveBMP(frame, files[i]) != 0) {
            fprintf(stderr, "Failed to render %s: %s\n", files[i], SDL_GetError());
            return 1;
        }
        tap(680, 447);
        if (dashboard_selection() != CI_VIEW || SDL_SaveBMP(frame, ci_files[i])) return 1;
        if (i == NORMAL) {
            tap(688, 392);
            if (SDL_SaveBMP(frame, "ci-next.bmp")) return 1;
        }
        tap(100, 447);
        if (dashboard_selection() != OVERVIEW) return 1;
    }
    click(560, 35, true);
    click(560, 35, false);
    for (int n = 0; n < NODE_COUNT; ++n) {
        lv_refr_now(NULL);
        click(120, 150 + 96 * n, true);
        click(120, 150 + 96 * n, false);
        lv_refr_now(NULL);
        if (dashboard_selection() != n) return 1;
        if (n == 0 && SDL_SaveBMP(frame, "detail.bmp") != 0) return 1;
        tap(680, 447);
        if (dashboard_selection() != CI_VIEW) return 1;
        tap(400, 447);
        if (dashboard_selection() != CLOCK_VIEW) return 1;
        tap(100, 447);
        if (dashboard_selection() != OVERVIEW) return 1;
    }
    return demo_current() != NORMAL;
}

static int live_snapshots(void)
{
    Dashboard model = {0};
    dashboard_start(&model, false);
    dashboard_ambient(true, 1750);
    dashboard_render(0);
    lv_refr_now(NULL);
    if (dashboard_selection() != CLOCK_VIEW || SDL_SaveBMP(frame, "clock-wait.bmp")) return 1;
    tap(400, 220);
    if (dashboard_selection() != OVERVIEW) return 1;
    tap(671, 35);
    if (!model.light.manual || model.light.level != 20) return 1;
    tap(650, 440);
    if (dashboard_selection() != CI_VIEW || model.light.level != 20) return 1;
    for (unsigned level = 40; level <= 100; level += 20) {
        tap(671, 35);
        if (!model.light.manual || model.light.level != level) return 1;
    }
    tap(100, 440);
    if (dashboard_selection() != OVERVIEW || model.light.level != 100) return 1;
    tap(671, 35);
    for (unsigned i = 0; i < 30; ++i) dashboard_ambient(true, 1750);
    if (model.light.manual || model.light.level != 37) return 1;
    Channel *cpu = &model.rx.channels[0][METRIC_CPU];
    MetricState tx = {0};
    const MetricSample sample = {.hundredths = 282, .evaluated_ms = 1798594841892ULL,
                              .observed_ms = 1798594828403ULL};
    const char *files[] = {"waiting.bmp", "current.bmp", "lost.bmp", "expired.bmp", "recovered.bmp"};
    const uint32_t times[] = {0, 1000, 8000, 91000, 92000};
    for (unsigned i = 0; i < sizeof(times) / sizeof(times[0]); ++i) {
        uint32_t now = simulated_ms = times[i];
        if (i == 1 || i == 4) {
            MetricSample reading = sample;
            if (i == 4) {
                reading.evaluated_ms += 90000;
                reading.observed_ms += 90000;
            }
            metric_update(&tx, now, FETCH_OK, &reading);
            uint8_t wire[SNAPSHOT_WIRE_MAX];
            size_t len = snapshot_encode(wire, "ryzen", METRIC_CPU, &tx, now);
            for (size_t j = 0; j < len; ++j) {
                snapshot_feed(&model.rx, wire[j], now);
            }
        }
        if (snapshot_online(cpu, now) != (i == 1 || i == 4) ||
            metric_is_stale(&cpu->state, now, METRIC_STALE_MS) != (i == 3)) {
            return 1;
        }
        dashboard_render(now);
        lv_refr_now(NULL);
        if (SDL_SaveBMP(frame, files[i]) != 0) {
            return 1;
        }
    }
    // Another observation arrives together with NTP. Prefer NTP until timeout.
    MetricSample next = tx.sample;
    next.evaluated_ms += 100;
    next.observed_ms += 100;
    simulated_ms += 100;
    metric_update(&tx, simulated_ms, FETCH_OK, &next);
    uint8_t reading[SNAPSHOT_WIRE_MAX];
    size_t n = snapshot_encode(reading, "ryzen", METRIC_CPU, &tx, simulated_ms);
    for (size_t i = 0; i < n; ++i) snapshot_feed(&model.rx, reading[i], simulated_ms);
    uint8_t time_wire[TIME_WIRE_MAX];
    size_t time_size = time_encode(time_wire, 1798729199000ULL);
    for (size_t i = 0; i < time_size; ++i) snapshot_feed(&model.rx, time_wire[i], simulated_ms);
    dashboard_render(simulated_ms);
    tap(400, 440);
    if (dashboard_selection() != CLOCK_VIEW || SDL_SaveBMP(frame, "clock-ntp.bmp")) return 1;
    // The first two digits are both zero at JST midnight in the NTP fixture.
    advance(1400);
    for (int y = 124; y < 324; ++y) {
        if (memcmp(&pixels[y][24], &pixels[y][140], 108 * sizeof(uint16_t))) return 1;
    }
    advance(UART_TIMEOUT_MS - 1400);
    n = snapshot_encode(reading, "ryzen", METRIC_CPU, &tx, simulated_ms);
    for (size_t i = 0; i < n; ++i) snapshot_feed(&model.rx, reading[i], simulated_ms);
    dashboard_render(simulated_ms);
    advance(40);
    // The Prometheus fixture is in the 10 o'clock hour, so the digits differ.
    bool different = false;
    for (int y = 124; y < 324; ++y)
        different |= memcmp(&pixels[y][24], &pixels[y][140], 108 * sizeof(uint16_t)) != 0;
    if (!different || SDL_SaveBMP(frame, "clock-live.bmp")) return 1;
    tap(650, 440);
    if (dashboard_selection() != CI_VIEW) return 1;
    CiSnapshot ci = {.status = FETCH_HTTP};
    uint8_t wire[CI_WIRE_MAX];
    size_t len = ci_encode(wire, &ci);
    for (size_t i = 0; i < len; ++i) snapshot_feed(&model.rx, wire[i], 100000);
    dashboard_render(simulated_ms = 100000);
    lv_refr_now(NULL);
    if (SDL_SaveBMP(frame, "ci-unavailable.bmp")) return 1;
    ci.status = FETCH_OK;
    ci.total = 23;
    for (unsigned i = 0; i < CI_LIMIT; ++i) {
        ci.tasks[i] = (CiTask){427, 3601 - i, 1, "build-and-publish", "build",
                               "a-very-long-derivation-name-that-needs-more-than-one-line.drv"};
    }
    len = ci_encode(wire, &ci);
    for (size_t i = 0; i < len; ++i) snapshot_feed(&model.rx, wire[i], 105000);
    dashboard_render(simulated_ms = 106000);
    lv_refr_now(NULL);
    tap(688, 392);
    tap(688, 392);
    if (SDL_SaveBMP(frame, "ci-limit.bmp")) return 1;
    dashboard_render(simulated_ms = 105000 + CI_STALE_MS);
    lv_refr_now(NULL);
    tap(100, 447);
    if (dashboard_selection() != OVERVIEW) return 1;
    advance(60000);
    if (dashboard_selection() != CLOCK_VIEW || SDL_SaveBMP(frame, "clock-offline.bmp")) return 1;
    tap(400, 220);
    return dashboard_selection() != OVERVIEW;
}

static int run(void)
{
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT ||
                (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)) {
                running = false;
            } else if ((event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP)
                       && event.button.button == SDL_BUTTON_LEFT) {
                click(event.button.x, event.button.y, event.type == SDL_MOUSEBUTTONDOWN);
            } else if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_EXPOSED) {
                lv_obj_invalidate(lv_screen_active());
            }
        }
        lv_timer_handler();
        SDL_Delay(10);
    }
    return 0;
}

int main(int argc, char **argv)
{
    bool live = argc == 2 && strcmp(argv[1], "--live-snapshots") == 0;
    bool capture = live || (argc == 2 && strcmp(argv[1], "--snapshots") == 0);
    if (SDL_Init(capture ? SDL_INIT_TIMER : SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    if (!capture) {
        window = SDL_CreateWindow("Homelab Display", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                  SCREEN_WIDTH, SCREEN_HEIGHT, 0);
    }
    frame = SDL_CreateRGBSurfaceWithFormatFrom(pixels, SCREEN_WIDTH, SCREEN_HEIGHT, 16,
                                               sizeof(pixels[0]), SDL_PIXELFORMAT_RGB565);
    if (!frame || (!capture && !window)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    lv_init();
    lv_tick_set_cb(capture ? simulated_tick : SDL_GetTicks);
    lv_display_t *display = lv_display_create(SCREEN_WIDTH, SCREEN_HEIGHT);
    lv_display_set_buffers(display, pixels, NULL, sizeof(pixels), LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, flush);
    pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(pointer, read_pointer);
    int result;
    if (live) {
        result = live_snapshots();
    } else {
        struct timespec ts = {0};
        timespec_get(&ts, TIME_UTC);
        demo_start(capture ? 1798729199000ULL : (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
        result = capture ? snapshots() : run();
    }
    lv_deinit();
    SDL_FreeSurface(frame);
    if (window) {
        SDL_DestroyWindow(window);
    }
    SDL_Quit();
    return result;
}
