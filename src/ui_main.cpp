#include "app_config.h"
#include "hal.h"
#include "ui.h"

// =====================================================================
//  ui_main.cpp -- ธีม + tabview 5 แท็บ + ฟังก์ชันช่วยสร้าง widget
// =====================================================================

namespace {

lv_obj_t *gTabview = nullptr;
lv_obj_t *gTabButtons = nullptr;
lv_obj_t *gSysContent = nullptr;
lv_obj_t *gSysPanel = nullptr;
int8_t gSysPanelIndex = -1;
hal::BatteryReading gBatteryReading;
lv_obj_t *gBatteryRawLabel = nullptr;
lv_obj_t *gBatteryVoltageLabel = nullptr;
lv_obj_t *gBatteryPercentLabel = nullptr;
lv_obj_t *gBatteryStateLabel = nullptr;
lv_obj_t *gBatteryGauge = nullptr;
lv_obj_t *gBatteryLevelBar = nullptr;
lv_obj_t *gBatteryChargeEtaLabel = nullptr;
lv_obj_t *gBatteryRuntimeLabel = nullptr;
lv_obj_t *gBatteryRemainingLabel = nullptr;
struct BatteryTrendSample { uint32_t timeMs; uint8_t percent; };
BatteryTrendSample gBatteryTrend[20] = {};
uint8_t gBatteryTrendCount = 0;
uint8_t gBatteryTrendNext = 0;
uint32_t gBatteryTrendLastSample = 0;
struct TabDef {
    const char *name;
    void (*build)(lv_obj_t *);
};
const TabDef TOP_TABS[] = {{"ADC", ui_ads1115_tab}, {"IO", ui_pcf8574_tab}, {"InfoDevice", ui_sys_menu_tab},
                           {"WiFi", ui_wifi_tab}, {" ", ui_battery_tab}};
constexpr uint8_t TOP_TAB_COUNT = sizeof(TOP_TABS) / sizeof(TOP_TABS[0]);
lv_obj_t *gTopTabPages[TOP_TAB_COUNT] = {};
bool gTopTabBuilt[TOP_TAB_COUNT] = {};
uint8_t gActiveTopTab = 2;
struct HeapUse { const char *name; uint32_t bytes; };
HeapUse gHeapUses[16] = {};
uint8_t gHeapUseCount = 0;

void appendHeapReport(char *out, size_t cap)
{
    size_t used = 0;
    out[0] = '\0';
    for (uint8_t i = 0; i < gHeapUseCount && used < cap; ++i) {
        const int n = snprintf(out + used, cap - used, "%s%s %u KB",
                               i == 0 ? "" : "\n", gHeapUses[i].name,
                               static_cast<unsigned>((gHeapUses[i].bytes + 512) / 1024));
        if (n < 0 || static_cast<size_t>(n) >= cap - used) break;
        used += static_cast<size_t>(n);
    }
}

void drawBatteryTab(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_DRAW_PART_BEGIN && code != LV_EVENT_DRAW_PART_END) return;
    lv_obj_draw_part_dsc_t *d = lv_event_get_draw_part_dsc(e);
    if (d->class_p != &lv_btnmatrix_class || d->type != LV_BTNMATRIX_DRAW_PART_BTN || d->id != 4) return;
    if (code == LV_EVENT_DRAW_PART_BEGIN) {
        d->label_dsc->opa = LV_OPA_TRANSP;
        return;
    }

    const lv_area_t *button = d->draw_area;
    const lv_coord_t w = 30, h = 16;
    lv_area_t body = {
        static_cast<lv_coord_t>(button->x1 + (lv_area_get_width(button) - w) / 2),
        static_cast<lv_coord_t>(button->y1 + (lv_area_get_height(button) - h) / 2),
        0, 0
    };
    body.x2 = static_cast<lv_coord_t>(body.x1 + w - 1);
    body.y2 = static_cast<lv_coord_t>(body.y1 + h - 1);
    const bool selected = lv_btnmatrix_get_selected_btn(lv_event_get_target(e)) == 4;
    const lv_color_t outline = selected ? lv_palette_main(LV_PALETTE_CYAN) : lv_palette_lighten(LV_PALETTE_GREY, 2);

    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_opa = LV_OPA_TRANSP;
    rect.border_width = 2;
    rect.border_color = outline;
    rect.radius = 3;
    lv_draw_rect(d->draw_ctx, &rect, &body);

    lv_area_t cap = {static_cast<lv_coord_t>(body.x2 + 1), static_cast<lv_coord_t>(body.y1 + 5),
                     static_cast<lv_coord_t>(body.x2 + 3), static_cast<lv_coord_t>(body.y1 + 10)};
    lv_draw_rect_dsc_init(&rect);
    rect.bg_opa = LV_OPA_COVER;
    rect.bg_color = outline;
    rect.radius = 2;
    lv_draw_rect(d->draw_ctx, &rect, &cap);

    if (gBatteryReading.valid && gBatteryReading.percent > 0) {
        const lv_coord_t fillW = gBatteryReading.percent * 19 / 100;
        lv_area_t fill = {static_cast<lv_coord_t>(body.x1 + 3), static_cast<lv_coord_t>(body.y1 + 4),
                          static_cast<lv_coord_t>(body.x1 + 2 + fillW), static_cast<lv_coord_t>(body.y2 - 3)};
        lv_draw_rect_dsc_init(&rect);
        rect.bg_opa = LV_OPA_COVER;
        rect.bg_color = gBatteryReading.percent <= 15 ? lv_palette_main(LV_PALETTE_RED) : lv_palette_main(LV_PALETTE_GREEN);
        rect.radius = 1;
        lv_draw_rect(d->draw_ctx, &rect, &fill);
    }
}

void refreshBattery(lv_timer_t *)
{
    gBatteryReading = hal::batteryRead();
    if (gBatteryReading.valid) {
        const int batteryMv = static_cast<int>(gBatteryReading.volts * 1000.0f + 0.5f);
        if (gBatteryRawLabel) lv_label_set_text_fmt(gBatteryRawLabel, "RAW %d    ADC %d mV", gBatteryReading.raw, static_cast<int>(gBatteryReading.adcVolts * 1000.0f + 0.5f));
        if (gBatteryVoltageLabel) lv_label_set_text_fmt(gBatteryVoltageLabel, "%d.%03d V", batteryMv / 1000, batteryMv % 1000);
        if (gBatteryPercentLabel) lv_label_set_text_fmt(gBatteryPercentLabel, "%u%%", gBatteryReading.percent);
        if (gBatteryGauge) lv_arc_set_value(gBatteryGauge, gBatteryReading.percent);
        if (gBatteryLevelBar) lv_bar_set_value(gBatteryLevelBar, gBatteryReading.percent, LV_ANIM_ON);
        if (gBatteryStateLabel) lv_label_set_text(gBatteryStateLabel, "A0 SIGNAL OK");

        const uint32_t now = millis();
        if (gBatteryTrendLastSample == 0 || now - gBatteryTrendLastSample >= 60000) {
            gBatteryTrend[gBatteryTrendNext] = {now, gBatteryReading.percent};
            gBatteryTrendNext = (gBatteryTrendNext + 1) % (sizeof(gBatteryTrend) / sizeof(gBatteryTrend[0]));
            if (gBatteryTrendCount < sizeof(gBatteryTrend) / sizeof(gBatteryTrend[0])) ++gBatteryTrendCount;
            gBatteryTrendLastSample = now;
        }

        const BatteryTrendSample *baseline = nullptr;
        uint32_t baselineAge = 0;
        for (uint8_t i = 0; i < gBatteryTrendCount; ++i) {
            const BatteryTrendSample &sample = gBatteryTrend[i];
            const uint32_t age = now - sample.timeMs;
            if (age >= 5UL * 60UL * 1000UL && age <= 19UL * 60UL * 1000UL && age > baselineAge) {
                baseline = &sample;
                baselineAge = age;
            }
        }

        if (gBatteryRemainingLabel) {
            const uint16_t remainingMah = static_cast<uint16_t>(
                (static_cast<uint32_t>(app::BATTERY_CAPACITY_MAH) * gBatteryReading.percent + 50) / 100);
            lv_label_set_text_fmt(gBatteryRemainingLabel, "~%u mAh estimated", remainingMah);
        }
        if (gBatteryReading.percent >= 99) {
            if (gBatteryChargeEtaLabel) lv_label_set_text(gBatteryChargeEtaLabel, "FULL");
            if (gBatteryRuntimeLabel) lv_label_set_text(gBatteryRuntimeLabel, "--");
        } else if (baseline && baselineAge > 0) {
            const int delta = static_cast<int>(gBatteryReading.percent) - baseline->percent;
            const float percentPerHour = static_cast<float>(delta) * 3600000.0f / baselineAge;
            auto formatEta = [](char *out, size_t size, float minutes) {
                if (minutes < 1.0f) { strlcpy(out, "<1 min", size); return; }
                if (minutes > 5999.0f) { strlcpy(out, ">99 h", size); return; }
                const uint32_t total = static_cast<uint32_t>(minutes + 0.5f);
                const uint32_t hours = total / 60;
                const uint32_t mins = total % 60;
                if (hours) snprintf(out, size, "~%uh %02um", static_cast<unsigned>(hours), static_cast<unsigned>(mins));
                else snprintf(out, size, "~%u min", static_cast<unsigned>(mins));
            };
            char eta[20];
            if (delta >= 2 && percentPerHour > 0.0f) {
                formatEta(eta, sizeof(eta), (100.0f - gBatteryReading.percent) * 60.0f / percentPerHour);
                if (gBatteryChargeEtaLabel) lv_label_set_text(gBatteryChargeEtaLabel, eta);
                if (gBatteryRuntimeLabel) lv_label_set_text(gBatteryRuntimeLabel, "CHARGING");
            } else if (delta <= -2 && percentPerHour < 0.0f) {
                if (gBatteryChargeEtaLabel) lv_label_set_text(gBatteryChargeEtaLabel, "NOT CHARGING");
                formatEta(eta, sizeof(eta), gBatteryReading.percent * 60.0f / -percentPerHour);
                if (gBatteryRuntimeLabel) lv_label_set_text(gBatteryRuntimeLabel, eta);
            } else {
                if (gBatteryChargeEtaLabel) lv_label_set_text(gBatteryChargeEtaLabel, "WAITING TREND");
                if (gBatteryRuntimeLabel) lv_label_set_text(gBatteryRuntimeLabel, "WAITING TREND");
            }
        } else {
            if (gBatteryChargeEtaLabel) lv_label_set_text(gBatteryChargeEtaLabel, "WAIT 5 MIN");
            if (gBatteryRuntimeLabel) lv_label_set_text(gBatteryRuntimeLabel, "WAIT 5 MIN");
        }
    } else {
        if (gBatteryRawLabel) lv_label_set_text(gBatteryRawLabel, "RAW --    ADC -- mV");
        if (gBatteryVoltageLabel) lv_label_set_text(gBatteryVoltageLabel, "--.--- V");
        if (gBatteryPercentLabel) lv_label_set_text(gBatteryPercentLabel, "--%");
        if (gBatteryGauge) lv_arc_set_value(gBatteryGauge, 0);
        if (gBatteryLevelBar) lv_bar_set_value(gBatteryLevelBar, 0, LV_ANIM_OFF);
        if (gBatteryStateLabel) lv_label_set_text(gBatteryStateLabel, "A0 READ ERROR - CHECK INPUT");
        if (gBatteryChargeEtaLabel) lv_label_set_text(gBatteryChargeEtaLabel, "--");
        if (gBatteryRuntimeLabel) lv_label_set_text(gBatteryRuntimeLabel, "--");
        if (gBatteryRemainingLabel) lv_label_set_text(gBatteryRemainingLabel, "CAPACITY --");
    }
    static uint32_t lastBatteryLog = 0;
    if (millis() - lastBatteryLog >= 10000) {
        lastBatteryLog = millis();
        Serial.printf("[BATTERY] A0 %s raw=%d adc=%d mV battery=%d mV level=%u%%\n",
                      gBatteryReading.valid ? "OK" : "READ_ERROR", gBatteryReading.raw,
                      static_cast<int>(gBatteryReading.adcVolts * 1000.0f + 0.5f),
                      static_cast<int>(gBatteryReading.volts * 1000.0f + 0.5f), gBatteryReading.percent);
    }
    if (gTabButtons) lv_obj_invalidate(gTabButtons);
}

void buildSysPanel(uint8_t index)
{
    static const char *names[] = {"Sys", "Disp", "Touch", "RGB", "Tone"};
    static void (*builders[])(lv_obj_t *) = {ui_system_tab, ui_display_tab, ui_touch_tab, ui_led_tab, ui_sound_tab};
    if (gSysContent == nullptr || index >= 5 || index == gSysPanelIndex) return;
    if (gSysPanel != nullptr) lv_obj_del(gSysPanel);

    const uint32_t before = ESP.getFreeHeap();
    gSysPanel = lv_obj_create(gSysContent);
    lv_obj_set_size(gSysPanel, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_pad_all(gSysPanel, 0, 0);
    lv_obj_set_flex_flow(gSysPanel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(gSysPanel, LV_SCROLLBAR_MODE_ACTIVE);
    gSysPanelIndex = static_cast<int8_t>(index);
    builders[index](gSysPanel);
    ui_memory_record(names[index], before, ESP.getFreeHeap());
}

void selectSysPanel(lv_event_t *e)
{
    const uint8_t index = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
    buildSysPanel(index);
}

void buildTopTab(uint8_t index)
{
    if (index >= TOP_TAB_COUNT || gTopTabBuilt[index]) return;
    const uint32_t before = ESP.getFreeHeap();
    TOP_TABS[index].build(gTopTabPages[index]);
    gTopTabBuilt[index] = true;
    const uint32_t after = ESP.getFreeHeap();
    ui_memory_record(TOP_TABS[index].name[0] == ' ' ? "Battery UI" : TOP_TABS[index].name, before, after);
    if (index == 2) buildSysPanel(0);
}

void clearTopTab(uint8_t index)
{
    if (index >= TOP_TAB_COUNT || !gTopTabBuilt[index] || index == 3) return; // Keep WiFi UI alive so its connect/save timer can finish.
    if (index == 0) ui_ads1115_leave();
    else if (index == 1) ui_pcf8574_leave();
    else if (index == 2) ui_sys_menu_leave();
    else if (index == 4) ui_battery_leave();
    lv_obj_clean(gTopTabPages[index]);
    gTopTabBuilt[index] = false;
}

void topTabChanged(lv_event_t *)
{
    if (gTabButtons == nullptr) return;
    const uint16_t index = lv_btnmatrix_get_selected_btn(gTabButtons);
    if (index >= TOP_TAB_COUNT || index == gActiveTopTab) return;
    clearTopTab(gActiveTopTab);
    gActiveTopTab = static_cast<uint8_t>(index);
    buildTopTab(gActiveTopTab);
}

void splashDone(lv_timer_t *t)
{
    lv_obj_t *splash = static_cast<lv_obj_t *>(t->user_data);
    lv_obj_del(splash);
    lv_timer_del(t);
    if (!hal::touchCal().valid) ui_calibrate_start(true);  // ยังไม่เคย calibrate -> เข้าหน้า calibrate เอง
}

void showSplash()
{
    lv_obj_t *s = ui_overlay();
    lv_obj_set_style_bg_color(s, lv_color_hex(0x0B1A2E), 0);
    lv_obj_set_flex_flow(s, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui_label(s, "ESP32 CYD Dev Level 2", &font_th_24, lv_palette_main(LV_PALETTE_CYAN));
    ui_label(s, app::APP_NAME);
    ui_label(s, "ตรวจจอ | จอสัมผัส | ไฟ RGB | เสียง", nullptr, lv_palette_lighten(LV_PALETTE_GREY, 2));
    char buf[48];
    snprintf(buf, sizeof(buf), "%s  |  จอ %s", app::FW_VERSION, hal::displayDriverName());
    ui_label(s, buf, nullptr, lv_palette_main(LV_PALETTE_GREY));
    lv_timer_create(splashDone, 1500, s);
}

}  // namespace

void ui_init()
{
    lv_disp_t *disp = lv_disp_get_default();
    lv_theme_t *th = lv_theme_default_init(disp, lv_palette_main(LV_PALETTE_BLUE), lv_palette_main(LV_PALETTE_CYAN), true, &font_th_16);
    lv_disp_set_theme(disp, th);

    gTabview = lv_tabview_create(lv_scr_act(), LV_DIR_TOP, UI_TAB_H);
    // ปิดการปัดซ้าย-ขวาเพื่อเปลี่ยนแท็บ: ลากแถบเลื่อน/วาดเส้นจะได้ไม่เปลี่ยนแท็บโดยไม่ตั้งใจ (กดที่ชื่อแท็บแทน)
    lv_obj_clear_flag(lv_tabview_get_content(gTabview), LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *tabBtns = lv_tabview_get_tab_btns(gTabview);
    gTabButtons = tabBtns;
    lv_obj_set_style_text_font(tabBtns, &font_th_16, 0);
    lv_obj_set_style_pad_all(tabBtns, 0, 0);
    lv_obj_add_event_cb(tabBtns, drawBatteryTab, LV_EVENT_DRAW_PART_END, nullptr);

    for (uint8_t i = 0; i < TOP_TAB_COUNT; ++i) {
        lv_obj_t *page = lv_tabview_add_tab(gTabview, TOP_TABS[i].name);
        gTopTabPages[i] = page;
        lv_obj_set_style_pad_all(page, 6, 0);
        lv_obj_set_style_pad_row(page, 6, 0);
        lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_scrollbar_mode(page, LV_SCROLLBAR_MODE_ACTIVE);
    }
    lv_tabview_set_act(gTabview, gActiveTopTab, LV_ANIM_OFF);
    buildTopTab(gActiveTopTab);
    lv_obj_add_event_cb(tabBtns, topTabChanged, LV_EVENT_VALUE_CHANGED, nullptr);

    // Reserve enough real tab-button width for the drawn battery glyph.
    lv_btnmatrix_set_btn_width(tabBtns, 4, 1);

    lv_timer_create(refreshBattery, app::BATTERY_POLL_MS, nullptr);

    showSplash();
}

void ui_memory_record(const char *name, uint32_t freeBefore, uint32_t freeAfter)
{
    uint8_t index = 0;
    while (index < gHeapUseCount && strcmp(gHeapUses[index].name, name) != 0) ++index;
    if (index == gHeapUseCount) {
        if (gHeapUseCount >= (sizeof(gHeapUses) / sizeof(gHeapUses[0]))) return;
        ++gHeapUseCount;
        gHeapUses[index].name = name;
    }
    gHeapUses[index].bytes = freeBefore > freeAfter ? freeBefore - freeAfter : 0;
}

void ui_memory_report(char *out, size_t capacity)
{
    if (out == nullptr || capacity == 0) return;
    appendHeapReport(out, capacity);
}

void ui_battery_tab(lv_obj_t *tab)
{
    lv_obj_t *root = lv_obj_create(tab);
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(root, 5, 0);
    lv_obj_set_style_pad_row(root, 7, 0);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *heading = lv_obj_create(root);
    lv_obj_remove_style_all(heading);
    lv_obj_set_size(heading, LV_PCT(100), 42);
    lv_obj_set_flex_flow(heading, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(heading, 0, 0);
    lv_obj_t *title = ui_label(heading, "BATTERY MONITOR", &font_th_24, lv_color_hex(0xF2F6FC));
    lv_obj_t *subtitle = ui_label(heading, "LiPo 1S   |   ADS1115 INPUT A0", nullptr, lv_color_hex(0x65C9D8));
    lv_obj_set_style_text_opa(subtitle, LV_OPA_80, 0);
    (void)title;

    lv_obj_t *hero = lv_obj_create(root);
    lv_obj_set_size(hero, LV_PCT(100), 164);
    lv_obj_set_style_radius(hero, 18, 0);
    lv_obj_set_style_bg_color(hero, lv_color_hex(0x101D31), 0);
    lv_obj_set_style_bg_opa(hero, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(hero, 1, 0);
    lv_obj_set_style_border_color(hero, lv_color_hex(0x28445D), 0);
    lv_obj_set_style_pad_all(hero, 8, 0);
    lv_obj_set_style_pad_column(hero, 12, 0);
    lv_obj_set_flex_flow(hero, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hero, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(hero, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *dial = lv_obj_create(hero);
    lv_obj_remove_style_all(dial);
    lv_obj_set_size(dial, 142, 142);
    gBatteryGauge = lv_arc_create(dial);
    lv_obj_set_size(gBatteryGauge, 132, 132);
    lv_obj_center(gBatteryGauge);
    lv_arc_set_range(gBatteryGauge, 0, 100);
    lv_arc_set_bg_angles(gBatteryGauge, 135, 45);
    lv_arc_set_value(gBatteryGauge, 0);
    lv_obj_remove_style(gBatteryGauge, nullptr, LV_PART_KNOB);
    lv_obj_set_style_arc_width(gBatteryGauge, 10, LV_PART_MAIN);
    lv_obj_set_style_arc_color(gBatteryGauge, lv_color_hex(0x24384B), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(gBatteryGauge, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_arc_width(gBatteryGauge, 10, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(gBatteryGauge, lv_color_hex(0x56D6C9), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(gBatteryGauge, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_clear_flag(gBatteryGauge, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *dialText = lv_obj_create(dial);
    lv_obj_remove_style_all(dialText);
    lv_obj_set_size(dialText, 86, 46);
    lv_obj_center(dialText);
    gBatteryPercentLabel = ui_label(dialText, "--%", &font_th_24, lv_color_hex(0xF1F7FF));
    lv_obj_center(gBatteryPercentLabel);

    lv_obj_t *readout = lv_obj_create(hero);
    lv_obj_remove_style_all(readout);
    lv_obj_set_size(readout, LV_PCT(58), 132);
    lv_obj_set_flex_flow(readout, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(readout, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(readout, 4, 0);
    gBatteryStateLabel = ui_label(readout, "READING A0", nullptr, lv_color_hex(0x65D9B9));
    ui_label(readout, "BATTERY VOLTAGE", nullptr, lv_color_hex(0x9FB1C7));
    gBatteryVoltageLabel = ui_label(readout, "--.--- V", &font_th_24, lv_color_hex(0xF5C76B));
    ui_label(readout, "ESTIMATED CHARGE", nullptr, lv_color_hex(0x9FB1C7));

    lv_obj_t *details = lv_obj_create(root);
    lv_obj_set_size(details, LV_PCT(100), 48);
    lv_obj_set_style_radius(details, 12, 0);
    lv_obj_set_style_bg_color(details, lv_color_hex(0x0C1727), 0);
    lv_obj_set_style_bg_opa(details, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(details, 1, 0);
    lv_obj_set_style_border_color(details, lv_color_hex(0x20364A), 0);
    lv_obj_set_style_pad_hor(details, 10, 0);
    lv_obj_set_style_pad_ver(details, 4, 0);
    lv_obj_set_flex_flow(details, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(details, 3, 0);
    lv_obj_clear_flag(details, LV_OBJ_FLAG_SCROLLABLE);
    gBatteryRawLabel = ui_label(details, "RAW --    ADC -- mV", nullptr, lv_color_hex(0xB8C7D8));

    lv_obj_t *timeRow = lv_obj_create(root);
    lv_obj_remove_style_all(timeRow);
    lv_obj_set_size(timeRow, LV_PCT(100), 56);
    lv_obj_set_flex_flow(timeRow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(timeRow, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(timeRow, LV_OBJ_FLAG_SCROLLABLE);
    auto makeTimeTile = [&](const char *caption, lv_obj_t **valueOut, uint32_t accent) {
        lv_obj_t *tile = lv_obj_create(timeRow);
        lv_obj_set_size(tile, LV_PCT(49), 54);
        lv_obj_set_style_radius(tile, 10, 0);
        lv_obj_set_style_bg_color(tile, lv_color_hex(0x101D31), 0);
        lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(tile, 1, 0);
        lv_obj_set_style_border_color(tile, lv_color_hex(0x28445D), 0);
        lv_obj_set_style_pad_all(tile, 4, 0);
        lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        ui_label(tile, caption, nullptr, lv_color_hex(0x9FB1C7));
        *valueOut = ui_label(tile, "WAIT 5 MIN", nullptr, lv_color_hex(accent));
    };
    makeTimeTile("TIME TO FULL", &gBatteryChargeEtaLabel, 0x65D9B9);
    makeTimeTile("RUNTIME LEFT", &gBatteryRuntimeLabel, 0xF5C76B);
    gBatteryRemainingLabel = ui_label(root, "~-- mAh estimated", nullptr, lv_color_hex(0x8295AA));

    gBatteryLevelBar = lv_bar_create(root);
    lv_obj_set_size(gBatteryLevelBar, LV_PCT(100), 12);
    lv_bar_set_range(gBatteryLevelBar, 0, 100);
    lv_bar_set_value(gBatteryLevelBar, 0, LV_ANIM_OFF);
    lv_obj_set_style_radius(gBatteryLevelBar, LV_RADIUS_CIRCLE, LV_PART_MAIN | LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(gBatteryLevelBar, lv_color_hex(0x24384B), LV_PART_MAIN);
    lv_obj_set_style_bg_color(gBatteryLevelBar, lv_color_hex(0x56D6C9), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_color(gBatteryLevelBar, lv_color_hex(0x91E68C), LV_PART_INDICATOR);
    lv_obj_set_style_bg_grad_dir(gBatteryLevelBar, LV_GRAD_DIR_HOR, LV_PART_INDICATOR);

    ui_label(root, "VOLTAGE TREND ESTIMATE   |   4000 mAh   |   LiPo 3.30-4.20 V", nullptr, lv_color_hex(0x8295AA));
    refreshBattery(nullptr);
}

void ui_battery_leave()
{
    gBatteryRawLabel = nullptr;
    gBatteryVoltageLabel = nullptr;
    gBatteryPercentLabel = nullptr;
    gBatteryStateLabel = nullptr;
    gBatteryGauge = nullptr;
    gBatteryLevelBar = nullptr;
    gBatteryChargeEtaLabel = nullptr;
    gBatteryRuntimeLabel = nullptr;
    gBatteryRemainingLabel = nullptr;
}

void ui_sys_menu_tab(lv_obj_t *tab)
{
    const uint32_t beforeChrome = ESP.getFreeHeap();
    lv_obj_t *menu = ui_row(tab);
    const char *names[] = {"Sys", "Disp", "Touch", "RGB", "Tone"};
    lv_obj_t *content = lv_obj_create(tab);
    lv_obj_remove_style_all(content);
    lv_obj_set_size(content, LV_PCT(100), UI_H - UI_TAB_H - 60);
    lv_obj_clear_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    const uint32_t beforePages = ESP.getFreeHeap();
    ui_memory_record("InfoDevice shell", beforeChrome, beforePages);
    gSysContent = content;
    gSysPanel = nullptr;
    gSysPanelIndex = -1;

    const uint32_t beforeButtons = ESP.getFreeHeap();
    for (uint32_t i = 0; i < 5; ++i) {
        lv_obj_t *button = ui_btn(menu, names[i], selectSysPanel, reinterpret_cast<void *>(static_cast<uintptr_t>(i)));
        lv_obj_set_size(button, 82, 30);
    }
    const uint32_t afterMenu = ESP.getFreeHeap();
    ui_memory_record("InfoDevice buttons", beforeButtons, afterMenu);
}

void ui_sys_menu_leave()
{
    gSysPanel = nullptr;
    gSysContent = nullptr;
    gSysPanelIndex = -1;
}

// ---------------------------------------------------------------------
//  ฟังก์ชันช่วย
// ---------------------------------------------------------------------
lv_obj_t *ui_card(lv_obj_t *parent, const char *title)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(card, 8, 0);
    lv_obj_set_style_pad_row(card, 6, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    if (title != nullptr) ui_label(card, title, nullptr, lv_palette_main(LV_PALETTE_CYAN));
    return card;
}

lv_obj_t *ui_row(lv_obj_t *parent)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, 6, 0);
    lv_obj_set_style_pad_row(row, 6, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    return row;
}

lv_obj_t *ui_label(lv_obj_t *parent, const char *text, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    if (font != nullptr) lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    return l;
}

lv_obj_t *ui_btn(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *user, lv_event_code_t code)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_style_pad_hor(b, 10, 0);
    lv_obj_set_style_pad_ver(b, 6, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    if (cb != nullptr) lv_obj_add_event_cb(b, cb, code, user);
    return b;
}

lv_obj_t *ui_switch_row(lv_obj_t *parent, const char *text, bool on, lv_event_cb_t cb)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    ui_label(row, text);
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, 46, 24);
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, nullptr);
    return sw;
}

lv_obj_t *ui_overlay()
{
    lv_obj_t *o = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, UI_W, UI_H);
    lv_obj_set_pos(o, 0, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_black(), 0);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t *ui_crosshair(lv_obj_t *parent, lv_color_t color)
{
    lv_obj_t *c = lv_obj_create(parent);
    lv_obj_remove_style_all(c);
    lv_obj_set_size(c, 41, 41);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *h = lv_obj_create(c);  // เส้นนอน
    lv_obj_remove_style_all(h);
    lv_obj_set_style_bg_opa(h, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(h, color, 0);
    lv_obj_set_size(h, 41, 1);
    lv_obj_set_pos(h, 0, 20);

    lv_obj_t *v = lv_obj_create(c);  // เส้นตั้ง
    lv_obj_remove_style_all(v);
    lv_obj_set_style_bg_opa(v, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(v, color, 0);
    lv_obj_set_size(v, 1, 41);
    lv_obj_set_pos(v, 20, 0);

    lv_obj_t *ring = lv_obj_create(c);  // วงกลมรอบเป้า
    lv_obj_remove_style_all(ring);
    lv_obj_set_size(ring, 21, 21);
    lv_obj_set_pos(ring, 10, 10);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(ring, 2, 0);
    lv_obj_set_style_border_color(ring, color, 0);
    for (lv_obj_t *part : {h, v, ring}) lv_obj_clear_flag(part, LV_OBJ_FLAG_CLICKABLE);  // แตะทะลุไปถึงพื้นหลัง
    return c;
}

void ui_crosshair_move(lv_obj_t *cross, int x, int y)
{
    lv_obj_set_pos(cross, x - 20, y - 20);
}

void ui_no_scroll(lv_obj_t *obj)
{
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_GESTURE_BUBBLE);
}
