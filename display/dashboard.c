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

typedef struct {
    lv_obj_t *row;
    lv_obj_t *value;
} CiRunLine;

static Dashboard *data;
static lv_obj_t *table, *detail, *link, *title;
static lv_obj_t *brightness_button, *brightness_label;
static lv_obj_t *graphs[METRIC_COUNT], *numbers[METRIC_COUNT], *ages[METRIC_COUNT];
static Row rows[NODE_COUNT];
static WallClock clock_time;
static lv_obj_t *clock_view, *clock_date;
static lv_obj_t *nav_indicator[3], *nav_ci;
static const int nav_views[] = {OVERVIEW, CLOCK_VIEW, CI_VIEW};
static int selected = CLOCK_VIEW;
enum { PER_PAGE = 4 };
static struct {
    lv_obj_t *line, *run, *attempt, *job, *kind, *activity, *elapsed;
} tasks[PER_PAGE];
static lv_obj_t *ci_view, *ci_message, *ci_summary, *ci_range, *ci_next;
static CiRunLine ci_latest, clock_latest;
static unsigned page;
static uint32_t tick;
static bool sample_mode;

// The bundled Montserrat font lacks the Japanese middle dot (U+30FB).
static bool middle_dot_glyph(const lv_font_t *font, lv_font_glyph_dsc_t *glyph,
                             uint32_t codepoint, uint32_t next)
{
    (void)font;
    (void)next;
    if (codepoint != 0x30fb) return false;
    *glyph = (lv_font_glyph_dsc_t){
        .adv_w = 12, .box_w = 4, .box_h = 4, .ofs_x = 4, .ofs_y = 5,
        .stride = 4, .format = LV_FONT_GLYPH_FORMAT_A8,
    };
    return true;
}

static const void *middle_dot_bitmap(lv_font_glyph_dsc_t *glyph, lv_draw_buf_t *buffer)
{
    (void)glyph;
    (void)buffer;
    static const uint8_t pixels[] = {
         24, 184, 184,  24,
        184, 255, 255, 184,
        184, 255, 255, 184,
         24, 184, 184,  24,
    };
    return pixels;
}

static lv_font_t ci_run_font;

static const lv_font_t middle_dot_font = {
    .get_glyph_dsc = middle_dot_glyph,
    .get_glyph_bitmap = middle_dot_bitmap,
    .static_bitmap = 1,
};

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

static bool render_ci_run(lv_obj_t *label)
{
    static const struct {
        const char *label;
        uint32_t color;
    } statuses[] = {
        [CI_RUN_UNKNOWN] = {"Unknown", MUTED},
        [CI_RUN_SUCCESS] = {"Success", 0x75d99b},
        [CI_RUN_FAILURE] = {"Failure", 0xff8787},
        [CI_RUN_RUNNING] = {"Running", 0x8dbdff},
        [CI_RUN_WAITING] = {"Waiting", 0xffce73},
        [CI_RUN_CANCELLED] = {"Cancelled", MUTED},
        [CI_RUN_SKIPPED] = {"Skipped", MUTED},
        [CI_RUN_BLOCKED] = {"Blocked", 0xffce73},
    };
    const CiRun *run = &data->rx.ci_run;
    if (!run->number || tick - data->rx.ci_run_received_ms >= CI_RUN_STALE_MS) return false;

    lv_label_set_text_fmt(label, "#%lu・%s", (unsigned long)run->number,
                          statuses[run->status].label);
    lv_obj_set_style_text_color(label, lv_color_hex(statuses[run->status].color), 0);
    return true;
}

static bool render_latest_ci(CiRunLine line, bool visible)
{
    visible = visible && render_ci_run(line.value);
    lv_obj_set_flag(line.row, LV_OBJ_FLAG_HIDDEN, !visible);
    return visible;
}

static void render_ci(void)
{
    const CiSnapshot *ci = &data->rx.ci;
    uint32_t age = tick - data->rx.ci_received_ms;
    const char *state = ci->status == FETCH_PENDING ? "Waiting" :
                        ci->status != FETCH_OK ? "Unavailable" :
                        age >= CI_STALE_MS ? "Stale" : NULL;
    char buf[48];
    if (state || !ci->total) {
        lv_snprintf(buf, sizeof(buf), "Nix CI    %s", state ? state : "Idle");
    } else {
        lv_snprintf(buf, sizeof(buf), "Nix CI    %u active", ci->total);
    }
    if (strcmp(lv_label_get_text(nav_ci), buf)) lv_label_set_text(nav_ci, buf);
    if (selected != CI_VIEW) return;
    unsigned count = state ? 0 : ci_count(ci);
    if (page * PER_PAGE >= count) page = 0;
    unsigned first = page * PER_PAGE;
    unsigned end = LV_MIN(first + PER_PAGE, count);
    lv_obj_set_flag(ci_next, LV_OBJ_FLAG_HIDDEN, count <= PER_PAGE);
    lv_obj_set_flag(ci_message, LV_OBJ_FLAG_HIDDEN, count > 0);
    bool show_latest = render_latest_ci(ci_latest, !state && !count);
    lv_obj_align(ci_message, LV_ALIGN_CENTER, 0, show_latest ? -16 : 0);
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

static void render_link(const char *connection)
{
    if (!connection && render_ci_run(link)) return;
    lv_label_set_text(link, connection ? connection : "CI unavailable");
    lv_obj_set_style_text_color(link, lv_color_hex(MUTED), 0);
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
    render_ci();
    if (selected == CLOCK_VIEW) {
        render_latest_ci(clock_latest, true);
        return;
    }
    if (selected == CI_VIEW) return;
    if (selected == OVERVIEW) {
        render_link(sample_mode || online == NODE_COUNT * METRIC_COUNT ? NULL :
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
    int section = view >= 0 ? OVERVIEW : view;
    for (unsigned i = 0; i < sizeof(nav_views) / sizeof(nav_views[0]); ++i) {
        lv_obj_set_flag(nav_indicator[i], LV_OBJ_FLAG_HIDDEN, nav_views[i] != section);
    }
    lv_obj_set_flag(clock_view, LV_OBJ_FLAG_HIDDEN, selected != CLOCK_VIEW);
    if (selected == CLOCK_VIEW) {
        wall_clock_advance(&clock_time, lv_tick_get());
        flip_update(clock_time.utc_ms, clock_date, true);
    }
    page = 0;
    lv_obj_set_flag(table, LV_OBJ_FLAG_HIDDEN, selected != OVERVIEW);
    lv_obj_set_flag(detail, LV_OBJ_FLAG_HIDDEN, selected < 0);
    lv_obj_set_flag(ci_view, LV_OBJ_FLAG_HIDDEN, selected != CI_VIEW);
    if (brightness_button) {
        lv_obj_set_flag(brightness_button, LV_OBJ_FLAG_HIDDEN, selected != OVERVIEW && selected != CI_VIEW);
    }
    if (selected >= 0) lv_label_set_text(title, nodes[selected].name);
    dashboard_render(sample_mode ? tick : lv_tick_get());
}

static void navigate(lv_event_t *event)
{
    int view = (intptr_t)lv_event_get_user_data(event);
    if (view != selected) show_view(view);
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
        lv_label_set_text_fmt(brightness_label, "Brightness  %u%%", light->level);
    } else {
        lv_label_set_text(brightness_label, light->ready ? "Brightness  Auto" : "Auto  /  ADC error");
    }
}

void dashboard_ambient(bool valid, uint16_t raw)
{
    Backlight *light = &data->light;
    bool ready = light->ready;
    backlight_sample(light, valid, raw);
    if (brightness_label && !light->manual && ready != light->ready) show_brightness();
}

static void action(lv_obj_t *obj, lv_event_cb_t cb, int index)
{
    lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(obj, cb, LV_EVENT_CLICKED, (void *)(intptr_t)index);
}

static void cycle_brightness(lv_event_t *event)
{
    (void)event;
    backlight_cycle(&data->light);
    show_brightness();
}

static void make_brightness(void)
{
    brightness_button = box(lv_screen_active(), 570, 10, 202, 50, 0x202020);
    action(brightness_button, cycle_brightness, 0);
    brightness_label = text(brightness_button, 0, 0, "", &lv_font_montserrat_18, WHITE);
    lv_obj_center(brightness_label);
    show_brightness();
}

static CiRunLine make_latest_ci(lv_obj_t *parent, lv_align_t align, int y)
{
    lv_obj_t *row = box(parent, 0, 0, LV_SIZE_CONTENT, LV_SIZE_CONTENT, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 5, 0);
    lv_obj_align(row, align, 0, y);
    text(row, 0, 0, "Last CI Status:", &ci_run_font, WHITE);
    lv_obj_t *value = text(row, 0, 0, "", &ci_run_font, MUTED);
    return (CiRunLine){.row = row, .value = value};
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
    clock_latest = make_latest_ci(clock_view, LV_ALIGN_TOP_MID, 359);
}

static void make_navigation(void)
{
    enum { NAV_Y = 415, NAV_HEIGHT = SCREEN_HEIGHT - NAV_Y };
    lv_obj_t *nav = box(lv_screen_active(), 0, NAV_Y, SCREEN_WIDTH, NAV_HEIGHT, 0);
    box(nav, 24, 0, 752, 1, RULE);
    const int positions[] = {24, 274, 526};
    for (unsigned i = 0; i < sizeof(nav_views) / sizeof(nav_views[0]); ++i) {
        lv_obj_t *tab = box(nav, positions[i], 1, 250, NAV_HEIGHT - 1, 0);
        action(tab, navigate, nav_views[i]);
        nav_indicator[i] = box(tab, 0, 0, 250, 2, WHITE);
        if (nav_views[i] == OVERVIEW) {
            lv_obj_t *brand = box(tab, 0, 0, LV_SIZE_CONTENT, 24, 0);
            lv_obj_center(brand);
            for (int j = 0; j < 3; ++j) box(brand, 9 * j, 14 - 7 * j, 6, 10 + 7 * j, WHITE);
            lv_obj_t *label = text(brand, 0, 0, "Homelab", &lv_font_montserrat_18, WHITE);
            lv_obj_align(label, LV_ALIGN_LEFT_MID, 36, 0);
        } else if (nav_views[i] == CLOCK_VIEW) {
            lv_obj_center(text(tab, 0, 0, "Clock", &lv_font_montserrat_18, WHITE));
        } else {
            nav_ci = text(tab, 0, 0, "", &lv_font_montserrat_18, WHITE);
            lv_obj_center(nav_ci);
        }
    }
}

static void make_table(void)
{
    table = box(lv_screen_active(), 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, BG);
    for (int i = 0; i < 3; ++i) {
        box(table, 28 + 9 * i, 38 - 7 * i, 6, 10 + 7 * i, WHITE);
    }
    text(table, 68, 17, "Homelab", &lv_font_montserrat_28, WHITE);
    link = text(table, 0, 0, "", &ci_run_font, MUTED);
    lv_obj_align(link, LV_ALIGN_TOP_MID, 0, 24);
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
}

static void make_detail(void)
{
    detail = box(lv_screen_active(), 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, BG);
    lv_obj_add_flag(detail, LV_OBJ_FLAG_HIDDEN);
    title = text(detail, 28, 22, "", &lv_font_montserrat_28, WHITE);
    lv_obj_set_size(title, 380, 37);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    text(detail, 567, 29, sample_mode ? "Sample  /  15 min" : "Last 15 minutes",
         &lv_font_montserrat_18, MUTED);
    for (int m = 0; m < METRIC_COUNT; ++m) {
        int y = 80 + 154 * m;
        text(detail, 28, y + 6, m == METRIC_CPU ? "CPU" : "Memory", &lv_font_montserrat_24, WHITE);
        numbers[m] = text(detail, 192, y, "", &lv_font_montserrat_28, WHITE);
        ages[m] = text(detail, 478, y + 9, "", &lv_font_montserrat_16, MUTED);
        graphs[m] = box(detail, 88, y + 53, 684, 94, BG);
        lv_obj_add_event_cb(graphs[m], draw_graph, LV_EVENT_DRAW_MAIN, (void *)(intptr_t)m);
        text(detail, 28, y + 46, "100%", &lv_font_montserrat_16, MUTED);
        text(detail, 48, y + 135, "0%", &lv_font_montserrat_16, MUTED);
    }
    text(detail, 88, 391, "-15 min", &lv_font_montserrat_16, MUTED);
    text(detail, 729, 391, "Now", &lv_font_montserrat_16, MUTED);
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
    text(ci_view, 28, 22, "Nix CI", &lv_font_montserrat_28, WHITE);
    ci_summary = text(ci_view, 0, 0, "", &lv_font_montserrat_18, MUTED);
    lv_obj_align(ci_summary, LV_ALIGN_TOP_MID, 0, 24);
    text(ci_view, 28, 80, "RUN", &lv_font_montserrat_16, MUTED);
    text(ci_view, 146, 80, "JOB / TYPE", &lv_font_montserrat_16, MUTED);
    text(ci_view, 360, 80, "ACTIVITY", &lv_font_montserrat_16, MUTED);
    text(ci_view, 688, 80, "ELAPSED", &lv_font_montserrat_16, MUTED);
    box(ci_view, 28, 112, 744, 1, RULE);
    ci_message = text(ci_view, 0, 0, "", &lv_font_montserrat_24, MUTED);
    lv_obj_center(ci_message);
    ci_latest = make_latest_ci(ci_view, LV_ALIGN_CENTER, 18);
    for (unsigned i = 0; i < PER_PAGE; ++i) {
        lv_obj_t *line = box(ci_view, 0, 113 + 64 * i, SCREEN_WIDTH, 64, BG);
        tasks[i].line = line;
        tasks[i].run = field(line, 28, 10, 110, false);
        tasks[i].attempt = field(line, 28, 34, 110, true);
        tasks[i].job = field(line, 146, 10, 202, false);
        tasks[i].kind = field(line, 146, 34, 202, true);
        tasks[i].activity = field(line, 360, 14, 282, false);
        lv_obj_set_height(tasks[i].activity, 48);
        tasks[i].elapsed = field(line, 646, 24, 126, false);
        lv_obj_set_style_text_align(tasks[i].elapsed, LV_TEXT_ALIGN_RIGHT, 0);
        if (i) box(line, 28, 0, 744, 1, RULE);
    }
    ci_range = text(ci_view, 28, 380, "", &lv_font_montserrat_18, MUTED);
    ci_next = box(ci_view, 604, 369, 168, 42, 0x202020);
    action(ci_next, next_page, 0);
    lv_obj_center(text(ci_next, 0, 0, "Next  >", &lv_font_montserrat_18, WHITE));
}

lv_obj_t *dashboard_start(Dashboard *model, bool demo)
{
    data = model;
    sample_mode = demo;
    ci_run_font = lv_font_montserrat_18;
    ci_run_font.fallback = &middle_dot_font;
    lv_obj_remove_flag(lv_screen_active(), LV_OBJ_FLAG_SCROLLABLE);
    make_table();
    make_detail();
    make_ci();
    make_clock();
    if (!sample_mode) make_brightness();
    make_navigation();
    show_view(CLOCK_VIEW);
    lv_timer_create(clock_timer, 16, NULL);
    return table;
}
