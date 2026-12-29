#include "dashboard.h"

static lv_obj_t *buttons[3];
static Scenario selected;

Scenario demo_current(void)
{
    return selected;
}

void demo_select(Scenario scenario)
{
    selected = scenario;
    Node nodes[NODE_COUNT] = {
        {.name = "Ryzen 7 3700X", .has_memory = true, .memory_hundredths = 6300},
        {.name = "ROCK 3B", .has_memory = true, .memory_hundredths = 4100},
        {.name = "Cubie A5E", .has_memory = true, .memory_hundredths = 2800},
    };
    const CpuSample samples[] = {
        {300000, 296000, 3200}, {300000, 288000, 800}, {300000, 281000, 5700}
    };
    for (int i = 0; i < NODE_COUNT; ++i) {
        cpu_update(&nodes[i].cpu, 300000, FETCH_OK, &samples[i]);
    }
    if (scenario == MISSING) {
        nodes[0].has_memory = false;
        nodes[1].has_memory = false;
        nodes[1].cpu = (CpuState){.status = FETCH_EMPTY};
    } else if (scenario == STALE) {
        nodes[1].cpu.last_tick_ms -= 120000;
        cpu_update(&nodes[1].cpu, 300000, FETCH_TIMEOUT, NULL);
    }
    dashboard_render(nodes, 300000);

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
    lv_label_set_text(caption, "SAMPLE DATA");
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
    demo_select(NORMAL);
}
