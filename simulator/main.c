#include "dashboard.h"
#include <SDL.h>
#include <stdio.h>
#include <string.h>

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

static int snapshots(void)
{
    const char *ci_files[] = {"ci.bmp", "idle.bmp", "ci-stale.bmp"};
    const char *files[] = {"normal.bmp", "missing.bmp", "stale.bmp"};
    for (unsigned i = 0; i < 3; ++i) {
        lv_refr_now(NULL);
        click(339 + 174 * i, 440, true);
        click(339 + 174 * i, 440, false);
        lv_refr_now(NULL);
        if (demo_current() != i || SDL_SaveBMP(frame, files[i]) != 0) {
            fprintf(stderr, "Failed to render %s: %s\n", files[i], SDL_GetError());
            return 1;
        }
        tap(126, 440);
        if (dashboard_selection() != CI_VIEW || SDL_SaveBMP(frame, ci_files[i])) return 1;
        if (i == NORMAL) {
            tap(688, 440);
            if (SDL_SaveBMP(frame, "ci-next.bmp")) return 1;
        }
        tap(83, 36);
        if (dashboard_selection() != OVERVIEW) return 1;
    }
    click(339, 440, true);
    click(339, 440, false);
    for (int n = 0; n < NODE_COUNT; ++n) {
        lv_refr_now(NULL);
        click(120, 150 + 96 * n, true);
        click(120, 150 + 96 * n, false);
        lv_refr_now(NULL);
        if (dashboard_selection() != n) return 1;
        if (n == 0 && SDL_SaveBMP(frame, "detail.bmp") != 0) return 1;
        click(83, 36, true);
        click(83, 36, false);
        if (dashboard_selection() != -1) return 1;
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
    for (unsigned level = 20; level <= 100; level += 20) {
        tap(660, 440);
        dashboard_ambient(true, 1750);
        if (!model.light.manual || model.light.level != level) return 1;
        if (level == 100 && SDL_SaveBMP(frame, "manual.bmp")) return 1;
    }
    tap(660, 440);
    for (unsigned i = 0; i < 20; ++i) dashboard_ambient(true, 1750);
    if (model.light.manual || model.light.level != 70) return 1;
    Channel *cpu = &model.rx.channels[0][METRIC_CPU];
    MetricState tx = {0};
    const MetricSample sample = {.hundredths = 282, .evaluated_ms = 1798594841892ULL,
                              .observed_ms = 1798594828403ULL};
    const char *files[] = {"waiting.bmp", "current.bmp", "lost.bmp", "expired.bmp", "recovered.bmp"};
    const uint32_t times[] = {0, 1000, 8000, 91000, 92000};
    for (unsigned i = 0; i < sizeof(times) / sizeof(times[0]); ++i) {
        uint32_t now = times[i];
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
    tap(126, 440);
    if (dashboard_selection() != CI_VIEW) return 1;
    CiSnapshot ci = {.status = FETCH_HTTP};
    uint8_t wire[CI_WIRE_MAX];
    size_t len = ci_encode(wire, &ci);
    for (size_t i = 0; i < len; ++i) snapshot_feed(&model.rx, wire[i], 93000);
    dashboard_render(93000);
    lv_refr_now(NULL);
    if (SDL_SaveBMP(frame, "ci-unavailable.bmp")) return 1;
    ci.status = FETCH_OK;
    ci.total = 23;
    for (unsigned i = 0; i < CI_LIMIT; ++i) {
        ci.tasks[i] = (CiTask){427, 3601 - i, 1, "build-and-publish", "build",
                               "a-very-long-derivation-name-that-needs-more-than-one-line.drv"};
    }
    len = ci_encode(wire, &ci);
    for (size_t i = 0; i < len; ++i) snapshot_feed(&model.rx, wire[i], 98000);
    dashboard_render(99000);
    lv_refr_now(NULL);
    tap(688, 440);
    tap(688, 440);
    if (SDL_SaveBMP(frame, "ci-limit.bmp")) return 1;
    dashboard_render(98000 + CI_STALE_MS);
    lv_refr_now(NULL);
    tap(83, 36);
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
    lv_tick_set_cb(SDL_GetTicks);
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
        demo_start();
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
