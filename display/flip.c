#include "flip.h"
#include <math.h>
#include <string.h>
#include <time.h>

enum { WIDTH = 108, HEIGHT = 200, HALF = HEIGHT / 2, DIGITS = 6,
       GLYPH_W = 84, GLYPH_H = 148, DASH = 10, FALL_MS = 244, FLIP_MS = 300 };

// Condensed numerals in an 84 x 148 grid. Closed contours use even-odd fill.
typedef struct { uint8_t x, y, cx, cy; } Segment;
#define L(x,y) {x,y,0,0}
#define Q(cx,cy,x,y) {x,y,cx,cy}
#define MOVE(x,y) {x,y,255,0}
static const Segment outlines[][20] = {
    {MOVE(42,0), Q(82,0,82,42), L(82,106), Q(82,148,42,148), Q(2,148,2,106),
     L(2,42), Q(2,0,42,0), MOVE(42,23), Q(28,23,28,41), L(28,107), Q(28,125,42,125),
     Q(56,125,56,107), L(56,41), Q(56,23,42,23)},
    {MOVE(11,24), L(40,2), L(60,2), L(60,146), L(34,146), L(34,35), L(11,51), L(11,24)},
    {MOVE(3,146), L(3,125), L(46,65), Q(56,51,56,39), Q(56,23,42,23),
     Q(28,23,28,41), L(28,49), L(3,49), L(3,41), Q(3,0,42,0), Q(81,0,81,39),
     Q(81,59,65,80), L(34,122), L(81,122), L(81,146), L(3,146)},
    {MOVE(3,43), Q(2,0,42,0), Q(81,0,81,39), Q(81,64,64,72), Q(82,79,82,105),
     Q(82,148,42,148), Q(1,148,2,103), L(27,103), Q(27,125,42,125), Q(56,125,56,104),
     Q(56,84,39,84), L(30,84), L(30,62), L(40,62), Q(55,62,55,41), Q(55,23,42,23),
     Q(28,23,28,43), L(3,43)},
    {MOVE(44,2), L(72,2), L(72,92), L(84,92), L(84,115), L(72,115), L(72,146),
     L(47,146), L(47,115), L(0,115), L(0,93), L(44,2),
     MOVE(47,43), L(24,92), L(47,92), L(47,43)},
    {MOVE(6,2), L(78,2), L(78,26), L(29,26), L(28,57), Q(37,51,49,51), Q(82,51,82,91),
     L(82,106), Q(82,148,42,148), Q(2,148,2,105), L(27,105), Q(27,125,42,125),
     Q(56,125,56,106), L(56,92), Q(56,74,42,74), Q(32,74,27,84), L(4,81), L(6,2)},
    {MOVE(80,40), L(55,40), Q(55,23,42,23), Q(28,23,28,43), L(28,62),
     Q(36,54,49,54), Q(82,54,82,94), L(82,107), Q(82,148,42,148), Q(2,148,2,106),
     L(2,44), Q(2,0,42,0), Q(80,0,80,40),
     MOVE(28,95), Q(28,77,42,77), Q(56,77,56,95), L(56,106), Q(56,125,42,125),
     Q(28,125,28,106), L(28,95)},
    {MOVE(3,2), L(81,2), L(81,23), L(40,146), L(12,146), L(54,26), L(3,26), L(3,2)},
    {MOVE(42,0), Q(80,0,80,39), Q(80,62,65,72), Q(82,81,82,106), Q(82,148,42,148),
     Q(2,148,2,106), Q(2,81,19,72), Q(4,62,4,39), Q(4,0,42,0),
     MOVE(42,22), Q(29,22,29,42), Q(29,62,42,62), Q(55,62,55,42), Q(55,22,42,22),
     MOVE(42,84), Q(56,84,56,105), Q(56,126,42,126), Q(28,126,28,105), Q(28,84,42,84)},
    // Nine is a rotated six.
    [DASH] = {MOVE(14,65), L(70,65), L(70,83), L(14,83), L(14,65)}
};
#undef L
#undef Q
#undef MOVE

static uint8_t mask[DASH + 1][GLYPH_H][GLYPH_W];

// Rasterize once at startup. At each subpixel row, toggle the inside flag
// at each edge crossing, including the inner contours of 0, 4, 6 and 8.
static void rasterize(int digit)
{
    enum { SCALE = 4 };
    static uint8_t edges[GLYPH_H * SCALE][GLYPH_W * SCALE / 8 + 1];
    memset(edges, 0, sizeof(edges));
    int x = 0, y = 0;
    for (unsigned i = 0; i < sizeof(outlines[digit]) / sizeof(Segment); ++i) {
        Segment s = outlines[digit][i];
        if (s.cx == 255) {
            x = s.x * SCALE;
            y = s.y * SCALE;
            continue;
        }
        if (!s.x && !s.y && !s.cx && !s.cy) break;
        int steps = s.cx || s.cy ? 12 : 1;
        int x0 = x, y0 = y;
        for (int j = 1; j <= steps; ++j) {
            int k = steps - j;
            int nx = (k*k*x0 + (2*j*k*s.cx + j*j*s.x)*SCALE) / (steps*steps);
            int ny = (k*k*y0 + (2*j*k*s.cy + j*j*s.y)*SCALE) / (steps*steps);
            for (int row = LV_MIN(y, ny); row < LV_MAX(y, ny); ++row) {
                int col = x + (2*(row-y) + 1)*(nx-x) / (2*(ny-y));
                edges[row][col / 8] ^= 1U << (col % 8);
            }
            x = nx;
            y = ny;
        }
    }
    for (int row = 0; row < GLYPH_H * SCALE; ++row) {
        unsigned inside = 0;
        for (int col = 0; col < GLYPH_W * SCALE; ++col) {
            inside ^= (edges[row][col / 8] >> (col % 8)) & 1;
            mask[digit][row / SCALE][col / SCALE] += inside;
        }
    }
}

typedef struct {
    lv_obj_t *image;
    lv_image_dsc_t source;
    uint16_t pixels[HEIGHT][WIDTH];
    int from, to;
} Tile;

static Tile tiles[DIGITS];
static uint16_t gray[8][256];

void flip_create(lv_obj_t *parent)
{
    // Ordered dithering keeps the shallow gradients smooth in RGB565.
    static const uint8_t threshold[] = {0, 4, 1, 5, 6, 2, 7, 3};
    for (int phase = 0; phase < 8; ++phase) {
        for (int i = 0; i < 256; ++i) {
            int shade = LV_MIN(255, i + threshold[phase]);
            int green = LV_MIN(255, i + threshold[phase] / 2);
            gray[phase][i] = (shade >> 3) << 11 | (green >> 2) << 5 | (shade >> 3);
        }
    }
    memset(mask, 0, sizeof(mask));
    for (int i = 0; i <= DASH; ++i) rasterize(i);
    for (int y = 0; y < GLYPH_H; ++y)
        for (int x = 0; x < GLYPH_W; ++x)
            mask[9][y][x] = mask[6][GLYPH_H - 1 - y][GLYPH_W - 1 - x];

    for (int i = 0; i < DIGITS; ++i) {
        Tile *t = &tiles[i];
        t->source = (lv_image_dsc_t){
            .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
                       .w = WIDTH, .h = HEIGHT, .stride = WIDTH * 2},
            .data_size = sizeof(t->pixels), .data = (const uint8_t *)t->pixels
        };
        t->image = lv_image_create(parent);
        lv_image_set_src(t->image, &t->source);
        lv_obj_set_pos(t->image, 24 + 264 * (i / 2) + 116 * (i % 2), 124);
        lv_obj_remove_flag(t->image, LV_OBJ_FLAG_CLICKABLE);
    }
}

static void draw_tile(Tile *t, int ms)
{
    // Project a hinged half-plate. Its old face recedes to the seam, then
    // the new face falls towards the lower stop and rebounds slightly.
    float p = (float)ms / FALL_MS;
    float angle = ms < FALL_MS ? 3.141593f * p * (0.5f + 0.5f*p) :
                  3.141593f - 0.25f * sinf(3.141593f * (ms - FALL_MS) / (FLIP_MS - FALL_MS));
    float tilt = cosf(angle);
    float depth = 0.09f * sinf(angle);
    bool falling = ms < FLIP_MS;
    for (int y = 0; y < HEIGHT; ++y) {
        bool top = y < HALF;
        int d = top ? HALF - 1 - y : y - HALF;
        int digit = falling && !top ? t->from : t->to;
        int src = d, scale = 1024, light = 256;
        if (falling && top == (tilt > 0)) {
            // Invert the perspective transform once per scanline.
            float inv = fabsf(tilt) + depth * (d + 0.5f) / HALF;
            int projected = (int)((d + 0.5f) / inv);
            if (projected < HALF) {
                src = projected;
                digit = top ? t->from : t->to;
                scale -= (int)(1024 * depth * src / HALF);
                light = 110 + (int)(146 * fabsf(tilt));
            } else {
                light = LV_MIN(256, 100 + (projected - HALF) * 5);
            }
        }

        int bg = top ? 38 + src / 8 : 37 - src / 9;
        int fg = top ? 251 : 229 + src / 6;
        if (src == HALF - 1) bg = top ? 76 : 16;
        if (d == 2) bg = top ? 68 : 18;
        if (d < 2) bg = fg = 0;
        int row = GLYPH_H / 2 + (top ? -1 - src : src);
        int u = GLYPH_W * 512 - WIDTH / 2 * scale + scale / 2;
        int inset = LV_MAX(0, src - (HALF - 6));
        inset = inset * inset / 6;
        for (int x = 0; x < WIDTH; ++x, u += scale) {
            unsigned col = (unsigned)u >> 10;
            int alpha = (unsigned)row < GLYPH_H && col < GLYPH_W ? mask[digit][row][col] : 0;
            int v = (bg * 16 + (fg - bg) * alpha) * light >> 12;
            int edge = LV_MIN(x, WIDTH - 1 - x);
            if (edge < inset) v = 0;
            if (d < 9 && edge >= 3 && edge <= 9) {
                v = edge == 3 || edge == 9 || d == 8 ? 0 : d < 2 ? 121 : 53;
            }
            t->pixels[y][x] = gray[(y % 2) * 4 + x % 4][v];
        }
    }
    lv_obj_invalidate(t->image);
}

void flip_update(uint64_t utc_ms, lv_obj_t *date, bool entering)
{
    static uint64_t previous;
    uint64_t second = utc_ms / 1000;
    int ms = utc_ms % 1000;
    if (entering || previous != second) {
        static const char *const days[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
        time_t jst = second + 9 * 3600;
        const struct tm *local = utc_ms ? gmtime(&jst) : NULL;
        int digits[DIGITS] = {DASH, DASH, DASH, DASH, DASH, DASH};
        if (local) {
            int pair[] = {local->tm_hour, local->tm_min, local->tm_sec};
            for (int i = 0; i < 3; ++i) {
                digits[2*i] = pair[i] / 10;
                digits[2*i+1] = pair[i] % 10;
            }
            if (entering || !previous || !(jst % 86400) || previous + 1 != second) {
                lv_label_set_text_fmt(date, "%04d  /  %02d  /  %02d     %s",
                                      1900 + local->tm_year, 1 + local->tm_mon, local->tm_mday,
                                      days[local->tm_wday]);
            }
        } else {
            lv_label_set_text(date, "Waiting for time");
        }
        bool animate = !entering && previous && second == previous + 1;
        for (int i = 0; i < DIGITS; ++i) {
            Tile *t = &tiles[i];
            // If a slow frame skipped the landing, settle any unchanged tile.
            bool unfinished = t->from != t->to;
            t->from = animate ? t->to : digits[i];
            t->to = digits[i];
            if (!animate || (unfinished && t->from == t->to)) draw_tile(t, FLIP_MS);
        }
        previous = second;
    }
    for (int i = 0; i < DIGITS; ++i) {
        Tile *t = &tiles[i];
        if (t->from == t->to) continue;
        draw_tile(t, LV_MIN(ms, FLIP_MS));
        if (ms >= FLIP_MS) t->from = t->to;
    }
}
