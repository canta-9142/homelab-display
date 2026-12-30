#include "dashboard.h"
#include "flip.h"
#include "wall_clock.h"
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
static WallClock clock_time;
static lv_obj_t *clock_view, *clock_date, *clock_ci;
static int selected = CLOCK_VIEW;
enum { PER_PAGE = 4 };
static struct {
    lv_obj_t *line, *run, *attempt, *job, *kind, *activity, *elapsed;
} tasks[PER_PAGE];
static lv_obj_t *ci_view, *ci_button, *ci_message, *ci_summary, *ci_range, *ci_next;
static unsigned page;
static uint32_t tick;
static bool sample_mode;

int dashboard_selection(void) { return selected; }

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

static void render_ci(void)
{
    const CiSnapshot *ci = &data->rx.ci;
    uint32_t age = tick - data->rx.ci_received_ms;
    const char *state = ci->status == FETCH_PENDING ? "Waiting" :
                        ci->status != FETCH_OK ? "Unavailable" :
                        age >= CI_STALE_MS ? "Stale" : NULL;
    if (selected == OVERVIEW || selected == CLOCK_VIEW) {
        lv_obj_t *button = selected == CLOCK_VIEW ? clock_ci : ci_button;
        char buf[48];
        if (state || !ci->total) {
            lv_snprintf(buf, sizeof(buf), "Nix CI    %s   >", state ? state : "Idle");
        } else {
            lv_snprintf(buf, sizeof(buf), "Nix CI    %u active   >", ci->total);
        }
        if (strcmp(lv_label_get_text(button), buf)) lv_label_set_text(button, buf);
        return;
    }
    unsigned count = state ? 0 : ci_count(ci);
    if (page * PER_PAGE >= count) page = 0;
    unsigned first = page * PER_PAGE;
    unsigned end = LV_MIN(first + PER_PAGE, count);
    lv_obj_set_flag(ci_next, LV_OBJ_FLAG_HIDDEN, count <= PER_PAGE);
    lv_obj_set_flag(ci_message, LV_OBJ_FLAG_HIDDEN, count > 0);
    if (count) {
        lv_label_set_text_fmt(ci_summary, "%u active", ci->total);
        lv_label_set_text_fmt(ci_range, "%u-%u of %u%s", first + 1, end, ci->total,
                              ci->total > CI_LIMIT ? "     /     Longest 12 shown" : "");
    } else {
        lv_label_set_text(ci_summary, state ? state : "Idle");
        lv_label_set_text(ci_message, !state ? "No running CI" :
                          ci->status == FETCH_PENDING ? "Waiting for CI data" :
                          ci->status == FETCH_OK ? "CI updates stopped" : "CI data unavailable");
        lv_label_set_text(ci_range, state ? "" : "All caught up");
    }
    for (unsigned i = 0; i < PER_PAGE; ++i) {
        lv_obj_set_flag(tasks[i].line, LV_OBJ_FLAG_HIDDEN, first + i >= end);
        if (first + i >= end) continue;
        const CiTask *t = &ci->tasks[first + i];
        unsigned seconds = t->elapsed_s + age / 1000;
        lv_label_set_text_fmt(tasks[i].run, "#%u", (unsigned)t->run);
        lv_label_set_text_fmt(tasks[i].attempt, "Try %u", t->attempt);
        lv_label_set_text(tasks[i].job, t->job);
        lv_label_set_text(tasks[i].kind, t->kind);
        lv_label_set_text(tasks[i].activity, t->activity);
        lv_label_set_text_fmt(tasks[i].elapsed, "%02u:%02u:%02u", seconds / 3600,
                              seconds / 60 % 60, seconds % 60);
    }
}

void dashboard_render(uint32_t now)
{
    tick = now;
    unsigned online = 0, received = 0;
    bool ntp = ntp_online(&data->rx, now);
    if (ntp) wall_clock_ntp(&clock_time, data->rx.ntp_utc_ms, data->rx.ntp_received_ms, now);
    for (int n = 0; n < NODE_COUNT; ++n) {
        for (int m = 0; m < METRIC_COUNT; ++m) {
            Channel *c = &data->rx.channels[n][m];
            if (snapshot_online(c, now)) {
                ++online;
                if (!ntp) wall_clock_sync(&clock_time, &c->state, now);
            }
            received += c->received;
            history_add(&data->history[n][m], &c->state);
        }
        if (selected == OVERVIEW) update_row(n);
    }
    if (selected < 0) render_ci();
    if (selected == CI_VIEW || selected == CLOCK_VIEW) return;
    if (selected == OVERVIEW) {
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

static void show_view(int view)
{
    selected = view;
    lv_obj_set_flag(clock_view, LV_OBJ_FLAG_HIDDEN, selected != CLOCK_VIEW);
    if (selected == CLOCK_VIEW) {
        wall_clock_advance(&clock_time, lv_tick_get());
        flip_update(clock_time.utc_ms, clock_date, true);
    }
    page = 0;
    lv_obj_set_flag(table, LV_OBJ_FLAG_HIDDEN, selected != OVERVIEW);
    lv_obj_set_flag(detail, LV_OBJ_FLAG_HIDDEN, selected < 0);
    lv_obj_set_flag(ci_view, LV_OBJ_FLAG_HIDDEN, selected != CI_VIEW);
    if (selected >= 0) lv_label_set_text(title, nodes[selected].name);
    dashboard_render(sample_mode ? tick : lv_tick_get());
}

static void navigate(lv_event_t *event)
{
    show_view((intptr_t)lv_event_get_user_data(event));
}

static void clock_timer(lv_timer_t *timer)
{
    (void)timer;
    wall_clock_advance(&clock_time, lv_tick_get());
    if (selected == CLOCK_VIEW) {
        flip_update(clock_time.utc_ms, clock_date, false);
    } else if (lv_display_get_inactive_time(NULL) >= 60000) {
        show_view(CLOCK_VIEW);
    }
}

void dashboard_demo_time(uint64_t utc_ms)
{
    clock_time = (WallClock){.utc_ms = utc_ms, .tick = lv_tick_get()};
    flip_update(utc_ms, clock_date, true);
}

static void show_brightness(void)
{
    const Backlight *light = &data->light;
    if (light->manual) {
        lv_label_set_text_fmt(brightness_label, "Manual  %u%%", light->level);
    } else {
        lv_label_set_text(brightness_label, light->ready ? "Brightness  Auto" : "ADC error");
    }
}

void dashboard_ambient(bool valid, uint16_t raw)
{
    Backlight *light = &data->light;
    bool ready = light->ready;
    backlight_sample(light, valid, raw);
    if (!light->manual && ready != light->ready) show_brightness();
}

static void cycle_brightness(lv_event_t *event)
{
    (void)event;
    backlight_cycle(&data->light);
    show_brightness();
}

static void action(lv_obj_t *obj, lv_event_cb_t cb, int index)
{
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(obj, cb, LV_EVENT_CLICKED, (void *)(intptr_t)index);
}

static void make_clock(void)
{
    clock_view = box(lv_screen_active(), 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0);
    action(clock_view, navigate, OVERVIEW);
    clock_date = text(clock_view, 0, 0, "", &lv_font_montserrat_28, WHITE);
    lv_obj_align(clock_date, LV_ALIGN_TOP_MID, 0, 48);
    for (int i = 0; i < 2; ++i) {
        int x = 262 + 264 * i;
        box(clock_view, x, 180, 12, 12, WHITE);
        box(clock_view, x, 256, 12, 12, WHITE);
    }
    flip_create(clock_view);
    box(clock_view, 24, 387, 752, 1, RULE);
    lv_obj_t *home = box(clock_view, 24, 388, 220, 92, 0);
    for (int i = 0; i < 3; ++i) box(home, 4 + 9*i, 37 - 7*i, 6, 10 + 7*i, WHITE);
    text(home, 44, 28, "Homelab   >", &lv_font_montserrat_18, WHITE);
    lv_obj_t *zone = text(clock_view, 0, 0, "JST", &lv_font_montserrat_16, DIM);
    lv_obj_align(zone, LV_ALIGN_TOP_MID, 0, 418);
    lv_obj_t *ci = box(clock_view, 524, 388, 252, 92, 0);
    action(ci, navigate, CI_VIEW);
    clock_ci = text(ci, 0, 0, "", &lv_font_montserrat_18, WHITE);
    lv_obj_align(clock_ci, LV_ALIGN_TOP_RIGHT, -4, 28);
}

static void make_table(void)
{
    table = box(lv_screen_active(), 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, BG);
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
    box(table, 28, 400, 744, 1, RULE);
    lv_obj_t *ci = box(table, 28, 413, sample_mode ? 212 : 252, 54, 0x202020);
    action(ci, navigate, CI_VIEW);
    ci_button = text(ci, 0, 0, "", &lv_font_montserrat_18, WHITE);
    lv_obj_center(ci_button);
    lv_obj_t *clock_button = box(table, 300, sample_mode ? 10 : 413, 234, 54, 0x202020);
    action(clock_button, navigate, CLOCK_VIEW);
    lv_obj_center(text(clock_button, 0, 0, "Clock", &lv_font_montserrat_18, WHITE));
    if (!sample_mode) {
        lv_obj_t *button = box(table, 554, 413, 218, 54, 0x202020);
        action(button, cycle_brightness, 0);
        brightness_label = text(button, 0, 0, "ADC error", &lv_font_montserrat_18, WHITE);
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

static void next_page(lv_event_t *event)
{
    (void)event;
    ++page;
    render_ci();
}

static lv_obj_t *field(lv_obj_t *parent, int x, int y, int width, bool muted)
{
    lv_obj_t *label = text(parent, x, y, "", muted ? &lv_font_montserrat_16 : &lv_font_montserrat_18,
                           muted ? MUTED : WHITE);
    lv_obj_set_size(label, width, 25);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    return label;
}

static void make_ci(void)
{
    ci_view = box(lv_screen_active(), 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, BG);
    lv_obj_add_flag(ci_view, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *back = box(ci_view, 24, 13, 120, 54, 0x202020);
    action(back, navigate, OVERVIEW);
    lv_obj_center(text(back, 0, 0, "<  Back", &lv_font_montserrat_18, WHITE));
    text(ci_view, 166, 22, "Nix CI", &lv_font_montserrat_28, WHITE);
    ci_summary = text(ci_view, 0, 0, "", &lv_font_montserrat_18, MUTED);
    lv_obj_align(ci_summary, LV_ALIGN_TOP_RIGHT, -28, 29);
    text(ci_view, 28, 80, "RUN", &lv_font_montserrat_16, MUTED);
    text(ci_view, 146, 80, "JOB / TYPE", &lv_font_montserrat_16, MUTED);
    text(ci_view, 360, 80, "ACTIVITY", &lv_font_montserrat_16, MUTED);
    text(ci_view, 688, 80, "ELAPSED", &lv_font_montserrat_16, MUTED);
    box(ci_view, 28, 112, 744, 1, RULE);
    ci_message = text(ci_view, 0, 0, "", &lv_font_montserrat_24, MUTED);
    lv_obj_center(ci_message);
    for (unsigned i = 0; i < PER_PAGE; ++i) {
        lv_obj_t *line = box(ci_view, 0, 113 + 72 * i, SCREEN_WIDTH, 71, BG);
        tasks[i].line = line;
        tasks[i].run = field(line, 28, 10, 110, false);
        tasks[i].attempt = field(line, 28, 39, 110, true);
        tasks[i].job = field(line, 146, 10, 202, false);
        tasks[i].kind = field(line, 146, 39, 202, true);
        tasks[i].activity = field(line, 360, 14, 282, false);
        lv_obj_set_height(tasks[i].activity, 48);
        tasks[i].elapsed = field(line, 646, 24, 126, false);
        lv_obj_set_style_text_align(tasks[i].elapsed, LV_TEXT_ALIGN_RIGHT, 0);
        if (i) box(line, 28, 0, 744, 1, RULE);
    }
    box(ci_view, 28, 400, 744, 1, RULE);
    ci_range = text(ci_view, 28, 429, "", &lv_font_montserrat_18, MUTED);
    ci_next = box(ci_view, 604, 413, 168, 54, 0x202020);
    action(ci_next, next_page, 0);
    lv_obj_center(text(ci_next, 0, 0, "Next  >", &lv_font_montserrat_18, WHITE));
}

lv_obj_t *dashboard_start(Dashboard *model, bool demo)
{
    data = model;
    sample_mode = demo;
    lv_obj_remove_flag(lv_screen_active(), LV_OBJ_FLAG_SCROLLABLE);
    make_table();
    make_detail();
    make_ci();
    make_clock();
    show_view(CLOCK_VIEW);
    lv_timer_create(clock_timer, 16, NULL);
    return table;
}
