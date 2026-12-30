#include "dashboard.h"
#include <string.h>

#define WHITE 0xffffff
#define MUTED 0xb5b5b5
#define DIM 0x858585
#define RULE 0x393939
#define BG 0x101010

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    return obj;
}

static lv_obj_t *text(lv_obj_t *parent, int x, int y, const char *str,
                      const lv_font_t *font, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, str);
    lv_obj_set_pos(label, x, y);
    return label;
}

typedef struct {
    lv_obj_t *value;
    lv_obj_t *bar;
} Meter;

typedef struct {
    Meter meter[METRIC_COUNT];
    lv_obj_t *status;
    lv_obj_t *age;
} Row;

static Dashboard *data;
static lv_obj_t *table, *detail, *link, *brightness_label, *title;
static lv_obj_t *graphs[METRIC_COUNT], *numbers[METRIC_COUNT], *ages[METRIC_COUNT];
static Row rows[NODE_COUNT];
static int selected = -1;
static uint32_t tick;
static bool sample_mode;
static unsigned brightness = 80;

int dashboard_selection(void) { return selected; }
unsigned dashboard_brightness(void) { return brightness; }

static void update_value(lv_obj_t *label, const MetricState *s, bool muted)
{
    lv_color_t color = lv_color_hex(muted ? DIM : WHITE);
    if (!lv_color_eq(lv_obj_get_style_text_color(label, 0), color)) {
        lv_obj_set_style_text_color(label, color, 0);
    }
    char buf[12] = "--";
    if (s->has_sample) {
        unsigned v = s->sample.hundredths;
        lv_snprintf(buf, sizeof(buf), "%u.%02u%%", v / 100, v % 100);
    }
    if (strcmp(lv_label_get_text(label), buf)) {
        lv_label_set_text(label, buf);
    }
}

static void format_age(char *buf, size_t len, uint32_t ms)
{
    unsigned sec = ms / 1000;
    if (sec < 60) {
        lv_snprintf(buf, len, "%us ago", sec);
    } else if (sec < 3600) {
        lv_snprintf(buf, len, "%um %us ago", sec / 60, sec % 60);
    } else {
        lv_snprintf(buf, len, "%uh ago", sec / 3600);
    }
}

static void update_row(int n)
{
    Row *row = &rows[n];
    uint32_t age = 0;
    unsigned valid = 0;
    bool lost = false, failed = false;
    for (int m = 0; m < METRIC_COUNT; ++m) {
        Channel *channel = &data->rx.channels[n][m];
        const MetricState *s = &channel->state;
        bool offline = !sample_mode && !snapshot_online(channel, tick);
        bool dim = offline || metric_is_stale(s, tick, METRIC_STALE_MS);
        lost |= offline;
        failed |= s->status != FETCH_OK;
        if (s->has_sample) {
            ++valid;
            uint32_t elapsed = metric_age_ms(s, tick);
            if (elapsed > age) {
                age = elapsed;
            }
        }
        Meter meter = row->meter[m];
        update_value(meter.value, s, dim);
        lv_obj_set_style_bg_color(meter.bar, lv_color_hex(dim ? DIM : WHITE), 0);
        unsigned width = s->has_sample ? (s->sample.hundredths * 140U + 5000) / 10000 : 0;
        lv_obj_set_width(meter.bar, width);
    }
    const char *status = "Current";
    if (!valid) status = "No data";
    else if (age >= METRIC_STALE_MS) status = "Stale";
    else if (lost) status = "UART lost";
    else if (valid < METRIC_COUNT) status = "Partial";
    else if (failed) status = "Last known";
    lv_label_set_text(row->status, status);
    char buf[24] = "--";
    if (valid) {
        format_age(buf, sizeof(buf), age);
    }
    lv_label_set_text(row->age, buf);
}

static void draw_graph(lv_event_t *event)
{
    if (selected < 0) return;
    int m = (intptr_t)lv_event_get_user_data(event);
    const MetricState *s = &data->rx.channels[selected][m].state;
    const History *h = &data->history[selected][m];
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t bounds;
    lv_obj_get_coords(graphs[m], &bounds);
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.width = 1;
    line.color = lv_color_hex(RULE);
    for (int i = 0; i <= 2; ++i) {
        int y = bounds.y1 + (bounds.y2 - bounds.y1) * i / 2;
        line.p1 = (lv_point_precise_t){bounds.x1, y};
        line.p2 = (lv_point_precise_t){bounds.x2, y};
        lv_draw_line(layer, &line);
    }
    line.color = lv_color_hex(metric_is_stale(s, tick, METRIC_STALE_MS) ? DIM : WHITE);
    uint64_t end = s->sample.observed_ms + metric_age_ms(s, tick);
    uint64_t previous = 0;
    lv_point_precise_t last = {0};
    for (unsigned i = 0; i < h->count; ++i) {
        Point p = h->points[i];
        uint64_t ago = end - p.observed_ms;
        if (ago > WINDOW_MS) continue;
        int x = bounds.x2 - 3 - (int)(ago * (bounds.x2 - bounds.x1 - 6) / WINDOW_MS);
        int y = bounds.y2 - 3 - p.hundredths * (bounds.y2 - bounds.y1 - 6) / 10000;
        if (previous && p.observed_ms - previous <= MAX_INTERVAL_MS) {
            line.width = 2;
            line.p1 = last;
            line.p2 = (lv_point_precise_t){x, y};
            lv_draw_line(layer, &line);
        }
        line.width = 5;
        line.p1 = (lv_point_precise_t){x - 2, y};
        line.p2 = (lv_point_precise_t){x + 3, y};
        lv_draw_line(layer, &line);
        last = (lv_point_precise_t){x, y};
        previous = p.observed_ms;
    }
}

void dashboard_render(uint32_t now)
{
    tick = now;
    unsigned online = 0, received = 0;
    for (int n = 0; n < NODE_COUNT; ++n) {
        for (int m = 0; m < METRIC_COUNT; ++m) {
            Channel *c = &data->rx.channels[n][m];
            online += snapshot_online(c, now);
            received += c->received;
            history_add(&data->history[n][m], &c->state);
        }
        if (selected < 0) update_row(n);
    }
    if (selected < 0) {
        lv_label_set_text(link, sample_mode ? "Sample data" :
                          online == NODE_COUNT * METRIC_COUNT ? "UART connected" :
                          online ? "UART partial" : received ? "UART lost" : "Waiting for UART");
        return;
    }
    for (int m = 0; m < METRIC_COUNT; ++m) {
        Channel *c = &data->rx.channels[selected][m];
        const MetricState *s = &c->state;
        bool lost = !sample_mode && !snapshot_online(c, now);
        bool stale = metric_is_stale(s, now, METRIC_STALE_MS);
        update_value(numbers[m], s, stale || lost);
        char age[24] = "No data";
        if (s->has_sample) format_age(age, sizeof(age), metric_age_ms(s, now));
        const char *status = lost ? "UART lost" : stale ? "Stale" : fetch_status_name(s->status);
        lv_label_set_text_fmt(ages[m], "%s  /  %s", age, status);
        lv_obj_invalidate(graphs[m]);
    }
}

static void navigate(lv_event_t *event)
{
    selected = (intptr_t)lv_event_get_user_data(event);
    if (selected >= 0) {
        lv_label_set_text(title, nodes[selected].name);
        lv_obj_add_flag(table, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(detail, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(detail, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(table, LV_OBJ_FLAG_HIDDEN);
    }
    dashboard_render(tick);
}

static void cycle_brightness(lv_event_t *event)
{
    (void)event;
    brightness = brightness == 100 ? 20 : brightness + 20;
    lv_label_set_text_fmt(brightness_label, "Brightness  %u%%", brightness);
}

static void action(lv_obj_t *obj, lv_event_cb_t cb, int index)
{
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(obj, cb, LV_EVENT_CLICKED, (void *)(intptr_t)index);
}

static void make_table(void)
{
    table = box(lv_screen_active(), 0, 0, SCREEN_WIDTH, sample_mode ? 400 : SCREEN_HEIGHT, BG);
    for (int i = 0; i < 3; ++i) {
        box(table, 28 + 9 * i, 38 - 7 * i, 6, 10 + 7 * i, WHITE);
    }
    text(table, 68, 17, "Homelab", &lv_font_montserrat_28, WHITE);
    link = text(table, 564, 24, "", &lv_font_montserrat_18, MUTED);
    text(table, 28, 80, "NODE", &lv_font_montserrat_16, MUTED);
    text(table, 254, 80, "CPU", &lv_font_montserrat_16, MUTED);
    text(table, 436, 80, "MEMORY", &lv_font_montserrat_16, MUTED);
    text(table, 620, 80, "UPDATE", &lv_font_montserrat_16, MUTED);
    for (int n = 0; n < NODE_COUNT; ++n) {
        lv_obj_t *row = box(table, 0, 112 + n * 96, SCREEN_WIDTH, 96, BG);
        action(row, navigate, n);
        box(row, 28, 0, 744, 1, RULE);
        lv_obj_t *name = text(row, 28, 31, nodes[n].name, &lv_font_montserrat_24, WHITE);
        lv_obj_set_size(name, 206, 33);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        for (int m = 0; m < METRIC_COUNT; ++m) {
            int x = 254 + 182 * m;
            rows[n].meter[m].value = text(row, x, 18, "", &lv_font_montserrat_28, WHITE);
            box(row, x, 63, 140, 6, RULE);
            rows[n].meter[m].bar = box(row, x, 63, 0, 6, WHITE);
        }
        rows[n].status = text(row, 620, 19, "", &lv_font_montserrat_18, WHITE);
        rows[n].age = text(row, 620, 47, "", &lv_font_montserrat_16, MUTED);
        text(row, 760, 33, ">", &lv_font_montserrat_18, MUTED);
    }
    if (!sample_mode) {
        box(table, 28, 400, 744, 1, RULE);
        text(table, 28, 430, "Tap a node for 15 min history", &lv_font_montserrat_16, MUTED);
        lv_obj_t *button = box(table, 554, 413, 218, 54, 0x202020);
        action(button, cycle_brightness, 0);
        brightness_label = text(button, 0, 0, "Brightness  80%", &lv_font_montserrat_18, WHITE);
        lv_obj_center(brightness_label);
    }
}

static void make_detail(void)
{
    detail = box(lv_screen_active(), 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, BG);
    lv_obj_add_flag(detail, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *back = box(detail, 24, 13, 120, 54, 0x202020);
    action(back, navigate, -1);
    lv_obj_center(text(back, 0, 0, "<  Back", &lv_font_montserrat_18, WHITE));
    title = text(detail, 166, 22, "", &lv_font_montserrat_28, WHITE);
    lv_obj_set_size(title, 380, 37);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    text(detail, 567, 29, sample_mode ? "Sample  /  15 min" : "Last 15 minutes",
         &lv_font_montserrat_18, MUTED);
    for (int m = 0; m < METRIC_COUNT; ++m) {
        int y = 87 + 184 * m;
        text(detail, 28, y + 6, m == METRIC_CPU ? "CPU" : "Memory", &lv_font_montserrat_24, WHITE);
        numbers[m] = text(detail, 192, y, "", &lv_font_montserrat_28, WHITE);
        ages[m] = text(detail, 478, y + 9, "", &lv_font_montserrat_16, MUTED);
        graphs[m] = box(detail, 88, y + 59, 684, 102, BG);
        lv_obj_add_event_cb(graphs[m], draw_graph, LV_EVENT_DRAW_MAIN, (void *)(intptr_t)m);
        text(detail, 28, y + 50, "100%", &lv_font_montserrat_16, MUTED);
        text(detail, 48, y + 149, "0%", &lv_font_montserrat_16, MUTED);
    }
    text(detail, 88, 446, "-15 min", &lv_font_montserrat_16, MUTED);
    text(detail, 729, 446, "Now", &lv_font_montserrat_16, MUTED);
}

void dashboard_start(Dashboard *model, bool demo)
{
    data = model;
    sample_mode = demo;
    lv_obj_remove_flag(lv_screen_active(), LV_OBJ_FLAG_SCROLLABLE);
    make_table();
    make_detail();
}
