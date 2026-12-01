#include <Arduino.h>

#include "app_config.h"
#include "hal.h"
#include "ui.h"

namespace {
lv_obj_t *gBusStatus;
lv_obj_t *gInputState[4];
lv_obj_t *gInputDot[4];
lv_obj_t *gLedButton[4];
lv_obj_t *gLedText[4];
lv_obj_t *gLedState[4];
lv_style_transition_dsc_t gTransition;
const lv_style_prop_t gTransitionProps[] = {LV_STYLE_BG_COLOR, LV_STYLE_BORDER_COLOR, LV_STYLE_PROP_INV};
const char *const gSwitchNames[] = {"SWITCH 0", "SWITCH 1", "SWITCH 2", "SWITCH 3"};

void refreshLedButton(uint8_t index)
{
    const bool on = hal::pcfLed(index);
    lv_label_set_text_fmt(gLedText[index], "L%u", index);
    lv_label_set_text(gLedState[index], on ? "ON" : "OFF");
    lv_obj_set_style_text_color(gLedState[index], lv_palette_main(on ? LV_PALETTE_GREEN : LV_PALETTE_GREY), 0);
    lv_obj_set_style_bg_color(gLedButton[index], lv_color_hex(on ? 0x087F5B : 0x26384A), 0);
}

void ledClicked(lv_event_t *event)
{
    const uint8_t index = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
    const bool on = !hal::pcfLed(index);
    const bool ok = hal::pcfSetLed(index, on);
    Serial.printf("[PCF8574] LED%u P%u -> %s, write %s\n", index, index, on ? "LOW (ON)" : "HIGH (OFF)", ok ? "ACK" : "FAILED");
    if (!ok) {
        lv_label_set_text(gBusStatus, "PCF8574 NOT FOUND - CHECK SDA/SCL AND ADDRESS 0x20");
        lv_obj_set_style_text_color(gBusStatus, lv_palette_main(LV_PALETTE_RED), 0);
        return;
    }
    refreshLedButton(index);
}

void refreshInputs(lv_timer_t *)
{
    uint8_t levels = 0xF0;
    if (!hal::pcfReadInputs(levels)) {
        lv_label_set_text(gBusStatus, "I2C DISCONNECTED - ADDRESS 0x20");
        lv_obj_set_style_text_color(gBusStatus, lv_palette_main(LV_PALETTE_RED), 0);
        for (uint8_t i = 0; i < 4; ++i) {
            lv_label_set_text(gInputState[i], "NO SIGNAL");
            lv_obj_set_style_bg_color(gInputDot[i], lv_palette_darken(LV_PALETTE_GREY, 2), 0);
        }
        return;
    }

    lv_label_set_text(gBusStatus, "CONNECTED  |  I2C 400 kHz  |  ADDRESS 0x20");
    lv_obj_set_style_text_color(gBusStatus, lv_palette_main(LV_PALETTE_GREEN), 0);
    for (uint8_t i = 0; i < 4; ++i) {
        const bool pressed = (levels & (1U << (i + 4))) == 0;
        lv_label_set_text(gInputState[i], pressed ? "PRESSED - LOW" : "READY - HIGH");
        lv_obj_set_style_text_color(gInputState[i], lv_palette_main(pressed ? LV_PALETTE_ORANGE : LV_PALETTE_GREY), 0);
        lv_obj_set_style_bg_color(gInputDot[i], lv_palette_main(pressed ? LV_PALETTE_ORANGE : LV_PALETTE_GREY), 0);
    }
}

lv_obj_t *inputCard(lv_obj_t *parent, uint8_t index)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, 214, 58);
    lv_obj_set_style_pad_all(card, 7, 0);
    lv_obj_set_style_radius(card, 10, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *dot = lv_obj_create(card);
    lv_obj_set_size(dot, 14, 14);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(dot, 0, 0);
    lv_obj_set_style_bg_color(dot, lv_palette_main(LV_PALETTE_GREY), 0);
    lv_obj_set_style_transition(dot, &gTransition, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(dot, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *name = ui_label(card, gSwitchNames[index], nullptr, lv_color_white());
    lv_obj_align(name, LV_ALIGN_TOP_LEFT, 23, 0);
    gInputState[index] = ui_label(card, "READING...", nullptr, lv_palette_main(LV_PALETTE_GREY));
    lv_obj_align(gInputState[index], LV_ALIGN_BOTTOM_LEFT, 23, 0);
    gInputDot[index] = dot;
    return card;
}
}  // namespace

void ui_pcf8574_tab(lv_obj_t *tab)
{
    lv_style_transition_dsc_init(&gTransition, gTransitionProps, lv_anim_path_ease_out, 220, 0, nullptr);

    lv_obj_t *hero = ui_card(tab, "PCF8574  |  I/O CONTROL");
    lv_obj_set_style_bg_color(hero, lv_color_hex(0x12263A), 0);
    lv_obj_set_style_radius(hero, 12, 0);
    ui_label(hero, "REAL-TIME I/O EXPANDER", &font_th_24, lv_palette_main(LV_PALETTE_CYAN));
    gBusStatus = ui_label(hero, "CHECKING I2C BUS...", nullptr, lv_palette_main(LV_PALETTE_GREY));

    lv_obj_t *out = ui_card(tab, "OUTPUT  |  P0-P3  |  CURRENT SINK");
    ui_label(out, "TAP TO TOGGLE  |  ON = LOW", nullptr, lv_palette_lighten(LV_PALETTE_GREY, 2));
    lv_obj_t *row = ui_row(out);
    for (uint8_t i = 0; i < 4; ++i) {
        lv_obj_t *item = lv_obj_create(row);
        lv_obj_remove_style_all(item);
        lv_obj_set_size(item, 98, 94);
        lv_obj_set_flex_flow(item, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(item, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(item, 2, 0);
        lv_obj_clear_flag(item, LV_OBJ_FLAG_SCROLLABLE);

        // 66 px is approximately 10 mm on the 3.5-inch 480x320 display.
        gLedButton[i] = lv_btn_create(item);
        lv_obj_set_size(gLedButton[i], 66, 66);
        lv_obj_set_style_radius(gLedButton[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_transition(gLedButton[i], &gTransition, LV_PART_MAIN | LV_STATE_DEFAULT);
        gLedText[i] = lv_label_create(gLedButton[i]);
        lv_obj_center(gLedText[i]);
        lv_obj_add_event_cb(gLedButton[i], ledClicked, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<uintptr_t>(i)));
        gLedState[i] = ui_label(item, "OFF", nullptr, lv_palette_main(LV_PALETTE_GREY));
        refreshLedButton(i);
    }

    lv_obj_t *in = ui_card(tab, "INPUT  |  P4-P7  |  ACTIVE LOW");
    ui_label(in, "10K PULL-UP  |  HIGH = READY  |  LOW = PRESSED", nullptr, lv_palette_lighten(LV_PALETTE_GREY, 2));
    row = ui_row(in);
    for (uint8_t i = 0; i < 4; ++i) inputCard(row, i);
    ui_label(tab, "A0 = A1 = A2 = GND  |  I2C ADDRESS 0x20", nullptr, lv_palette_main(LV_PALETTE_CYAN));

    refreshInputs(nullptr);
    lv_timer_create(refreshInputs, app::PCF8574_POLL_MS, nullptr);
}
