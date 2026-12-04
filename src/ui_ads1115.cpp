#include <Arduino.h>

#include "app_config.h"
#include "hal.h"
#include "ui.h"

namespace {
constexpr float INPUT_FULL_SCALE_V = 3.3f;
const lv_color_t colors[4] = {lv_color_hex(0x38D9FF), lv_color_hex(0xA78BFA), lv_color_hex(0x34D399), lv_color_hex(0xFFB454)};
lv_obj_t *gStatus;
lv_obj_t *gGraphic;
lv_obj_t *gGauge;
lv_obj_t *gValue;
lv_obj_t *gVolt;
lv_obj_t *gArc;
lv_obj_t *gChannelButtons[4];
lv_obj_t *gReadouts[4];
lv_obj_t *gMiniArcs[4];
lv_obj_t *gMiniValues[4];
lv_obj_t *gMiniChannels[4];
float gVolts[4] = {};
int16_t gRaw[4] = {};
bool gValid[4] = {};
uint8_t gSelected = 0;
bool gGaugeMode = false;
bool gReading = false;
lv_timer_t *gRefreshTimer = nullptr;

void setVoltageText(lv_obj_t *label, float voltage, uint8_t decimals)
{
    const int32_t factor = decimals == 2 ? 100 : 1000;
    const int32_t scaled = static_cast<int32_t>(voltage * factor + (voltage >= 0 ? 0.5f : -0.5f));
    const uint32_t magnitude = static_cast<uint32_t>(scaled < 0 ? -scaled : scaled);
    const char sign = scaled < 0 ? '-' : '+';
    // LVGL's compact formatter on this build does not provide reliable %f support.
    char text[16];
    if (decimals == 2) {
        snprintf(text, sizeof(text), "%c%u.%02u", sign, static_cast<unsigned>(magnitude / 100), static_cast<unsigned>(magnitude % 100));
    } else {
        snprintf(text, sizeof(text), "%c%u.%03u", sign, static_cast<unsigned>(magnitude / 1000), static_cast<unsigned>(magnitude % 1000));
    }
    lv_label_set_text(label, text);
}

void gaugeAnim(void *obj, int32_t value)
{
    lv_arc_set_value(static_cast<lv_obj_t *>(obj), value);
}

void animateArc(lv_obj_t *arc, int target, uint16_t duration)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, arc);
    lv_anim_set_values(&a, lv_arc_get_value(arc), target);
    lv_anim_set_time(&a, duration);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, gaugeAnim);
    lv_anim_start(&a);
}

void animateGauge(int target) { animateArc(gArc, target, 130); }

void selectChannel(uint8_t channel)
{
    if (channel > 3) return;
    gSelected = channel;
    for (uint8_t i = 0; i < 4; ++i) {
        if (!gChannelButtons[i]) continue;
        lv_obj_set_style_border_color(gChannelButtons[i], colors[i], 0);
        lv_obj_set_style_border_width(gChannelButtons[i], i == gSelected ? 3 : 1, 0);
        lv_obj_set_style_bg_opa(gChannelButtons[i], i == gSelected ? LV_OPA_30 : LV_OPA_10, 0);
        lv_obj_set_style_bg_color(gChannelButtons[i], colors[i], 0);
    }
    lv_obj_set_style_arc_color(gArc, colors[gSelected], LV_PART_INDICATOR);
}

void setMode(bool gauge)
{
    gGaugeMode = gauge;
    if (gauge) {
        lv_obj_add_flag(gGraphic, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(gGauge, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(gGraphic, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(gGauge, LV_OBJ_FLAG_HIDDEN);
    }
}

void modeClicked(lv_event_t *e)
{
    setMode(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)) != 0);
}

void channelClicked(lv_event_t *e)
{
    selectChannel(static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e))));
}

void miniGaugeClicked(lv_event_t *e)
{
    selectChannel(static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e))));
    setMode(true);
}

void refresh(lv_timer_t *)
{
    if (gReading) return;
    gReading = true;
    bool allOk = true;
    for (uint8_t i = 0; i < 4; ++i) {
        gValid[i] = hal::ads1115Read(i, gRaw[i], gVolts[i]);
        if (!gValid[i]) allOk = false;
        if (gReadouts[i]) {
            if (gValid[i]) lv_label_set_text_fmt(gReadouts[i], "%+.3f V", gVolts[i]);
            else lv_label_set_text(gReadouts[i], "--.--- V");
        }
        if (gMiniArcs[i] && gValid[i]) {
            const int percent = constrain((int)((gVolts[i] / INPUT_FULL_SCALE_V) * 100.0f), 0, 100);
            animateArc(gMiniArcs[i], percent, 180);
            setVoltageText(gMiniValues[i], gVolts[i], 2);
        } else if (gMiniValues[i]) {
            lv_label_set_text(gMiniValues[i], "---");
        }
    }
    if (allOk) {
        lv_label_set_text(gStatus, LV_SYMBOL_OK "  0x48  /  400 kHz");
        lv_obj_set_style_text_color(gStatus, lv_color_hex(0x34D399), 0);
    } else {
        lv_label_set_text(gStatus, LV_SYMBOL_WARNING "  CHECK I2C  /  0x48");
        lv_obj_set_style_text_color(gStatus, lv_color_hex(0xFF6B78), 0);
    }
    if (gValue && gValid[gSelected]) {
        const int mv = (int)(gVolts[gSelected] * 1000.0f);
        setVoltageText(gValue, gVolts[gSelected], 3);
        lv_label_set_text_fmt(gVolt, "V   /   %d mV", mv);
        const int percent = constrain((int)((gVolts[gSelected] / INPUT_FULL_SCALE_V) * 100.0f), 0, 100);
        if (gGaugeMode) animateGauge(percent);
    } else if (gValue) {
        lv_label_set_text(gValue, "---");
        lv_label_set_text(gVolt, "NO SIGNAL");
    }
    static uint32_t lastDebug = 0;
    const uint32_t now = millis();
    if (now - lastDebug >= 1000) {
        lastDebug = now;
        Serial.printf("[ADS1115] %s A0=%s%d/%+.3fV A1=%s%d/%+.3fV A2=%s%d/%+.3fV A3=%s%d/%+.3fV\n",
                      allOk ? "OK" : "READ_ERROR",
                      gValid[0] ? "" : "ERR:", gRaw[0], gVolts[0],
                      gValid[1] ? "" : "ERR:", gRaw[1], gVolts[1],
                      gValid[2] ? "" : "ERR:", gRaw[2], gVolts[2],
                      gValid[3] ? "" : "ERR:", gRaw[3], gVolts[3]);
    }
    gReading = false;
}

lv_obj_t *channelCard(lv_obj_t *parent, uint8_t i)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, 216, 104);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(card, 9, 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x102338), 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0x203B52), 0);
    lv_obj_set_style_pad_all(card, 7, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(card, miniGaugeClicked, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<uintptr_t>(i)));

    lv_obj_t *dial = lv_arc_create(card);
    gMiniArcs[i] = dial;
    lv_obj_set_size(dial, 86, 86);
    lv_arc_set_range(dial, 0, 100);
    lv_arc_set_bg_angles(dial, 0, 359);
    lv_arc_set_value(dial, 0);
    lv_obj_remove_style(dial, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(dial, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(dial, 7, LV_PART_MAIN);
    lv_obj_set_style_arc_color(dial, lv_color_hex(0x203B52), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(dial, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_arc_width(dial, 7, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(dial, colors[i], LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(dial, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_arc_set_bg_angles(dial, 90, 89);  // start at 6 o'clock; nearly full 360-degree ring
    gMiniChannels[i] = lv_label_create(dial);
    lv_obj_set_style_text_font(gMiniChannels[i], &font_th_16, 0);
    lv_obj_set_style_text_color(gMiniChannels[i], colors[i], 0);
    lv_label_set_text_fmt(gMiniChannels[i], "A%u", i);
    lv_obj_align(gMiniChannels[i], LV_ALIGN_CENTER, 0, -13);
    gMiniValues[i] = lv_label_create(dial);
    lv_obj_set_style_text_font(gMiniValues[i], &font_th_16, 0);
    lv_obj_set_style_text_color(gMiniValues[i], lv_color_hex(0xE6F4FF), 0);
    lv_label_set_text(gMiniValues[i], "---");
    lv_obj_align(gMiniValues[i], LV_ALIGN_CENTER, 0, 9);

    gReadouts[i] = nullptr;
    return card;
}

void buildGauge(lv_obj_t *parent)
{
    gGauge = lv_obj_create(parent);
    lv_obj_remove_style_all(gGauge);
    lv_obj_set_size(gGauge, LV_PCT(100), 220);
    lv_obj_set_flex_flow(gGauge, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(gGauge, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(gGauge, 0, 0);
    lv_obj_clear_flag(gGauge, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *dial = lv_obj_create(gGauge);
    lv_obj_remove_style_all(dial);
    lv_obj_set_size(dial, 200, 200);
    gArc = lv_arc_create(dial);
    lv_obj_set_size(gArc, 184, 184);
    lv_obj_center(gArc);
    lv_arc_set_range(gArc, 0, 100);
    lv_arc_set_bg_angles(gArc, 135, 45);
    lv_arc_set_rotation(gArc, 0);
    lv_arc_set_value(gArc, 0);
    lv_obj_remove_style(gArc, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(gArc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(gArc, 12, LV_PART_MAIN);
    lv_obj_set_style_arc_color(gArc, lv_color_hex(0x203B52), LV_PART_MAIN);
    lv_obj_set_style_arc_width(gArc, 12, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(gArc, colors[gSelected], LV_PART_INDICATOR);

    gValue = lv_label_create(dial);
    lv_obj_set_style_text_font(gValue, &font_th_24, 0);
    lv_obj_set_style_text_color(gValue, lv_color_hex(0xF1F7FF), 0);
    lv_label_set_text(gValue, "+0.000");
    lv_obj_align(gValue, LV_ALIGN_CENTER, 0, -7);
    gVolt = ui_label(dial, "V   /   0 mV", nullptr, lv_color_hex(0x8FA8BB));
    lv_obj_align(gVolt, LV_ALIGN_CENTER, 0, 20);

    lv_obj_t *selector = lv_obj_create(gGauge);
    lv_obj_remove_style_all(selector);
    lv_obj_set_size(selector, 260, 42);
    lv_obj_set_flex_flow(selector, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(selector, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(selector, 10, 0);
    for (uint8_t i = 0; i < 4; ++i) {
        gChannelButtons[i] = lv_btn_create(selector);
        lv_obj_set_size(gChannelButtons[i], 48, 38);
        lv_obj_set_style_radius(gChannelButtons[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(gChannelButtons[i], colors[i], 0);
        lv_obj_set_style_bg_opa(gChannelButtons[i], i == 0 ? LV_OPA_30 : LV_OPA_10, 0);
        lv_obj_set_style_border_color(gChannelButtons[i], colors[i], 0);
        lv_obj_set_style_border_width(gChannelButtons[i], i == 0 ? 3 : 1, 0);
        lv_obj_t *label = lv_label_create(gChannelButtons[i]);
        lv_label_set_text_fmt(label, "A%u", i);
        lv_obj_center(label);
        lv_obj_add_event_cb(gChannelButtons[i], channelClicked, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<uintptr_t>(i)));
    }
}
}  // namespace

void ui_ads1115_tab(lv_obj_t *tab)
{
    lv_obj_set_style_bg_color(tab, lv_color_hex(0x091522), 0);
    lv_obj_set_style_pad_all(tab, 6, 0);
    lv_obj_set_style_pad_row(tab, 4, 0);
    lv_obj_set_flex_align(tab, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *top = lv_obj_create(tab);
    lv_obj_remove_style_all(top);
    lv_obj_set_size(top, LV_PCT(100), 34);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top, 12, 0);
    ui_label(top, LV_SYMBOL_CHARGE, &font_th_24, lv_color_hex(0x38D9FF));
    gStatus = ui_label(top, LV_SYMBOL_REFRESH "  STARTING  /  ADS1115", nullptr, lv_color_hex(0x8FA8BB));
    lv_obj_t *graphBtn = ui_btn(top, LV_SYMBOL_LIST, modeClicked, reinterpret_cast<void *>(0));
    lv_obj_t *gaugeBtn = ui_btn(top, LV_SYMBOL_GPS, modeClicked, reinterpret_cast<void *>(1));
    lv_obj_set_style_bg_color(graphBtn, lv_color_hex(0x17334A), 0);
    lv_obj_set_style_bg_color(gaugeBtn, lv_color_hex(0x17334A), 0);

    gGraphic = lv_obj_create(tab);
    lv_obj_remove_style_all(gGraphic);
    lv_obj_set_size(gGraphic, LV_PCT(100), 218);
    lv_obj_set_flex_flow(gGraphic, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(gGraphic, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(gGraphic, 8, 0);
    lv_obj_set_style_pad_row(gGraphic, 4, 0);
    lv_obj_clear_flag(gGraphic, LV_OBJ_FLAG_SCROLLABLE);
    for (uint8_t i = 0; i < 4; ++i) channelCard(gGraphic, i);

    buildGauge(tab);
    setMode(false);
    gRefreshTimer = lv_timer_create(refresh, app::ADS1115_POLL_MS, nullptr);
    refresh(nullptr);
}

void ui_ads1115_leave()
{
    if (gRefreshTimer != nullptr) {
        lv_timer_del(gRefreshTimer);
        gRefreshTimer = nullptr;
    }
    gReading = false;
}
