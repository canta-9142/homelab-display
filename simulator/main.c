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

static int snapshots(void)
{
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
    }
    click(339, 440, true);
    click(339, 440, false);
    return demo_current() != NORMAL;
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
    bool capture = argc == 2 && strcmp(argv[1], "--snapshots") == 0;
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
    demo_start();
    int result = capture ? snapshots() : run();
    lv_deinit();
    SDL_FreeSurface(frame);
    if (window) {
        SDL_DestroyWindow(window);
    }
    SDL_Quit();
    return result;
}
