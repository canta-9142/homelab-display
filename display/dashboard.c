#include "dashboard.h"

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

static void meter(lv_obj_t *root, int x, int y, bool present, unsigned value, uint32_t color)
{
    const int width = 134;
    box(root, x, y + 65, width, 6, RULE);
    if (!present) {
        text(root, x, y + 13, "--", &lv_font_montserrat_36, DIM);
        return;
    }

    char number[8];
    lv_snprintf(number, sizeof(number), "%u%%", (value + 50) / 100);
    text(root, x, y + 13, number, &lv_font_montserrat_36, color);
    int fill = (value * width + 5000) / 10000;
    if (fill > 0) {
        box(root, x, y + 65, fill, 6, color);
    }
}

static void row(lv_obj_t *root, const Node *node, int y, uint32_t now)
{
    const CpuState *cpu = &node->cpu;
    bool stale = cpu_is_stale(cpu, now, CPU_STALE_MS);
    uint32_t ink = stale ? DIM : WHITE;
    box(root, 28, y, 744, 1, RULE);
    text(root, 28, y + 29, node->name, &lv_font_montserrat_24, ink);
    meter(root, 254, y, cpu->has_sample, cpu->sample.cpu_hundredths, ink);
    meter(root, 436, y, node->has_memory, node->memory_hundredths, ink);

    const char *status = stale ? "Stale" : !cpu->has_sample ? "No data" :
                         cpu->status != FETCH_OK ? "Fetch error" :
                         !node->has_memory ? "Partial" : "Current";
    text(root, 620, y + 18, status, &lv_font_montserrat_18, WHITE);
    char age[24];
    unsigned seconds = cpu_age_ms(cpu, now) / 1000;
    if (!cpu->has_sample) {
        lv_snprintf(age, sizeof(age), "%s", fetch_status_name(cpu->status));
    } else if (seconds < 60) {
        lv_snprintf(age, sizeof(age), "%us ago", seconds);
    } else {
        lv_snprintf(age, sizeof(age), "%um %us ago", seconds / 60, seconds % 60);
    }
    text(root, 620, y + 46, age, &lv_font_montserrat_16, MUTED);
}

void dashboard_render(const Node nodes[NODE_COUNT], uint32_t now)
{
    static lv_obj_t *table;
    if (!table) {
        table = box(lv_screen_active(), 0, 0, SCREEN_WIDTH, 400, BG);
        for (int i = 0; i < 3; ++i) {
            box(table, 28 + 9 * i, 38 - 7 * i, 6, 10 + 7 * i, WHITE);
        }
        text(table, 68, 17, "Homelab", &lv_font_montserrat_28, WHITE);
        text(table, 28, 80, "NODE", &lv_font_montserrat_16, MUTED);
        text(table, 254, 80, "CPU", &lv_font_montserrat_16, MUTED);
        text(table, 436, 80, "MEMORY", &lv_font_montserrat_16, MUTED);
        text(table, 620, 80, "UPDATE", &lv_font_montserrat_16, MUTED);
    }
    static lv_obj_t *rows;
    if (rows) {
        lv_obj_delete(rows);
    }
    rows = box(table, 0, 112, SCREEN_WIDTH, 288, BG);
    for (int i = 0; i < NODE_COUNT; ++i) {
        row(rows, &nodes[i], i * 96, now);
    }
}

// Live view keeps the last measurement visible and distinguishes the two links.
void live_render(const char *name, const Receiver *rx, uint32_t now)
{
    static lv_obj_t *value, *bar, *observed, *age, *fetch, *link, *freshness;
    if (!value) {
        lv_obj_t *root = box(lv_screen_active(), 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, BG);
        for (int i = 0; i < 3; ++i) {
            box(root, 28 + 9 * i, 38 - 7 * i, 6, 10 + 7 * i, WHITE);
        }
        text(root, 68, 17, "Homelab", &lv_font_montserrat_28, WHITE);
        link = text(root, 560, 25, "", &lv_font_montserrat_18, MUTED);
        box(root, 28, 74, 744, 1, RULE);
        lv_obj_t *host = text(root, 28, 105, name, &lv_font_montserrat_36, WHITE);
        lv_obj_set_width(host, 505);
        lv_label_set_long_mode(host, LV_LABEL_LONG_DOT);
        freshness = text(root, 560, 116, "", &lv_font_montserrat_24, WHITE);
        text(root, 28, 186, "CPU usage", &lv_font_montserrat_24, MUTED);
        value = text(root, 560, 177, "", &lv_font_montserrat_36, WHITE);
        box(root, 28, 244, 744, 12, RULE);
        bar = box(root, 28, 244, 0, 12, WHITE);
        box(root, 28, 312, 744, 1, RULE);
        text(root, 28, 346, "OBSERVED / UTC", &lv_font_montserrat_16, MUTED);
        text(root, 318, 346, "AGE", &lv_font_montserrat_16, MUTED);
        text(root, 560, 346, "FETCH", &lv_font_montserrat_16, MUTED);
        observed = text(root, 28, 382, "", &lv_font_montserrat_24, WHITE);
        age = text(root, 318, 382, "", &lv_font_montserrat_24, WHITE);
        fetch = text(root, 560, 382, "", &lv_font_montserrat_24, WHITE);
    }

    const CpuState *cpu = &rx->cpu;
    bool online = snapshot_online(rx, now);
    bool stale = cpu_is_stale(cpu, now, CPU_STALE_MS);
    lv_label_set_text(link, online ? "UART connected" : rx->received ? "UART lost" : "Waiting for UART");
    lv_label_set_text(fetch, rx->received ? fetch_status_name(cpu->status) : "--");
    lv_label_set_text(freshness, !cpu->has_sample ? "No data" : stale ? "Stale" :
                      (!online || cpu->status != FETCH_OK) ? "Last known" : "Current");
    if (!cpu->has_sample) {
        lv_label_set_text(value, "--");
        lv_label_set_text(observed, "--");
        lv_label_set_text(age, "--");
        lv_obj_set_width(bar, 0);
        return;
    }
    uint32_t ink = stale ? DIM : WHITE;
    unsigned pct = cpu->sample.cpu_hundredths;
    unsigned utc = cpu->sample.observed_ms / 1000 % 86400;
    unsigned secs = cpu_age_ms(cpu, now) / 1000;
    lv_obj_set_style_text_color(value, lv_color_hex(ink), 0);
    lv_obj_set_style_bg_color(bar, lv_color_hex(ink), 0);
    lv_label_set_text_fmt(value, "%u.%02u%%", pct / 100, pct % 100);
    lv_obj_set_width(bar, (pct * 744 + 5000) / 10000);
    lv_label_set_text_fmt(observed, "%02u:%02u:%02u", utc / 3600, utc / 60 % 60, utc % 60);
    if (secs < 60) {
        lv_label_set_text_fmt(age, "%us", secs);
    } else {
        lv_label_set_text_fmt(age, "%um %us", secs / 60, secs % 60);
    }
}
