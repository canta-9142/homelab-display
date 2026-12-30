#include "dashboard.h"

static lv_obj_t *buttons[3];
static Scenario selected;
static Dashboard demo;

Scenario demo_current(void)
{
    return selected;
}

void demo_select(Scenario scenario)
{
    selected = scenario;
    demo = (Dashboard){0};
    const unsigned base[NODE_COUNT][METRIC_COUNT] = {{3200, 6300}, {800, 4100}, {5700, 2800}};
    const uint32_t now = 1200000;
    for (int n = 0; n < NODE_COUNT; ++n) {
        for (int m = 0; m < METRIC_COUNT; ++m) {
            MetricState *s = &demo.rx.channels[n][m].state;
            if (scenario == MISSING && (n == 1 || (n == 0 && m == METRIC_MEMORY))) {
                s->status = FETCH_EMPTY;
                continue;
            }
            for (int i = HISTORY_SIZE - 1; i >= 0; --i) {
                if ((scenario == STALE && n == 1 && i < 4) ||
                    (scenario == MISSING && i >= 10 && i < 14)) continue;
                uint32_t time = now - 30000 * i;
                MetricSample sample = {
                    .evaluated_ms = time, .observed_ms = time - 4000 - n * 7000,
                    .hundredths = base[n][m] + (i * i * 317 + i * 13) % (m ? 450 : 2900)
                };
                metric_update(s, time, FETCH_OK, &sample);
                history_add(&demo.history[n][m], s);
            }
            if (scenario == STALE && n == 1) metric_update(s, now, FETCH_TIMEOUT, NULL);
        }
    }
    dashboard_render(now);

    for (unsigned i = 0; i < 3; ++i) {
        lv_obj_set_style_bg_color(buttons[i], lv_color_hex(i == scenario ? 0xffffff : 0x202020), 0);
        lv_obj_set_style_text_color(buttons[i], lv_color_hex(i == scenario ? 0x101010 : 0xffffff), 0);
    }
}

static void clicked(lv_event_t *event)
{
    for (unsigned i = 0; i < 3; ++i) {
        if (buttons[i] == lv_event_get_target(event)) {
            demo_select(i);
            return;
        }
    }
}

void demo_start(void)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x101010), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    static const char *const labels[] = {"Normal", "Missing", "Stale"};
    lv_obj_t *caption = lv_label_create(screen);
    lv_label_set_text(caption, "Tap a node");
    lv_obj_set_pos(caption, 28, 430);
    lv_obj_set_style_text_font(caption, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(caption, lv_color_hex(0xb5b5b5), 0);
    for (int i = 0; i < 3; ++i) {
        lv_obj_t *button = buttons[i] = lv_obj_create(screen);
        lv_obj_remove_style_all(button);
        lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(button, 170, 54);
        lv_obj_set_pos(button, 254 + i * 174, 413);
        lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
        lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);
        lv_obj_t *label = lv_label_create(button);
        lv_obj_set_style_text_font(label, &lv_font_montserrat_18, 0);
        lv_label_set_text(label, labels[i]);
        lv_obj_center(label);
    }
    dashboard_start(&demo, true);
    demo_select(NORMAL);
}
