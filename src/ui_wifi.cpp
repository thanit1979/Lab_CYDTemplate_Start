#include <WiFi.h>
#include <Preferences.h>
#include <cstring>

#include "ui.h"

namespace {
lv_obj_t *gSsid = nullptr;
lv_obj_t *gPassword = nullptr;
lv_obj_t *gNetworks = nullptr;
lv_obj_t *gStatus = nullptr;
lv_obj_t *gKeyboard = nullptr;
bool gScanning = false;
bool gConnecting = false;
bool gScanMessage = false;
uint32_t gConnectStarted = 0;
uint32_t gScanStarted = 0;
char gLastStatus[128] = {};
uint32_t gWifiFreeBefore = 0;
bool gWifiBaselineSet = false;
Preferences gWifiPrefs;
bool gPrefsReady = false;
bool gPendingSave = false;

void showKeyboard(lv_event_t *e)
{
    lv_keyboard_set_textarea(gKeyboard, static_cast<lv_obj_t *>(lv_event_get_target(e)));
    lv_obj_clear_flag(gKeyboard, LV_OBJ_FLAG_HIDDEN);
}

void keyboardEvent(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY || code == LV_EVENT_CANCEL) lv_obj_add_flag(gKeyboard, LV_OBJ_FLAG_HIDDEN);
}

void chooseNetwork(lv_event_t *)
{
    char ssid[33] = {};
    lv_dropdown_get_selected_str(gNetworks, ssid, sizeof(ssid));
    if (ssid[0] != '\0') lv_textarea_set_text(gSsid, ssid);
}

void scanNetworks(lv_event_t *)
{
    if (gScanning) return;
    if (!gWifiBaselineSet) {
        gWifiFreeBefore = ESP.getFreeHeap();
        gWifiBaselineSet = true;
    }
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.scanDelete();
    gScanMessage = false;
    gScanStarted = millis();
    const int result = WiFi.scanNetworks(true, true);
    if (result == WIFI_SCAN_FAILED) {
        gScanMessage = true;
        lv_label_set_text_fmt(gStatus, "เริ่มสแกนไม่สำเร็จ (WiFi status %d)", static_cast<int>(WiFi.status()));
        return;
    }
    gScanning = true;
    lv_label_set_text(gStatus, "กำลังค้นหาเครือข่าย WiFi...");
}

void connectNetwork(lv_event_t *)
{
    lv_obj_add_flag(gKeyboard, LV_OBJ_FLAG_HIDDEN);
    const char *ssid = lv_textarea_get_text(gSsid);
    const char *password = lv_textarea_get_text(gPassword);
    if (ssid == nullptr || ssid[0] == '\0') {
        lv_label_set_text(gStatus, "กรุณาเลือกหรือกรอกชื่อ WiFi");
        return;
    }
    if (!gWifiBaselineSet) {
        gWifiFreeBefore = ESP.getFreeHeap();
        gWifiBaselineSet = true;
    }
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.persistent(false); // credential storage is handled explicitly by Preferences below
    WiFi.disconnect(false, false);
    gScanMessage = false;
    gPendingSave = true;
    WiFi.begin(ssid, password);
    gConnecting = true;
    gConnectStarted = millis();
    lv_label_set_text(gStatus, "กำลังเชื่อมต่อ...");
}

void disconnectNetwork(lv_event_t *)
{
    WiFi.disconnect(false, false);
    gConnecting = false;
    lv_label_set_text(gStatus, "ตัดการเชื่อมต่อแล้ว");
}

void forgetNetwork(lv_event_t *)
{
    WiFi.disconnect(false, false);
    gConnecting = false;
    gPendingSave = false;
    if (gPrefsReady) {
        gWifiPrefs.remove("ssid");
        gWifiPrefs.remove("pass");
    }
    lv_textarea_set_text(gSsid, "");
    lv_textarea_set_text(gPassword, "");
    gLastStatus[0] = '\0';
    lv_label_set_text(gStatus, "ลบเครือข่ายที่บันทึกไว้แล้ว");
}

void tick(lv_timer_t *)
{
    if (gScanning) {
        const int count = WiFi.scanComplete();
        if (count >= 0) {
            char options[512] = {};
            size_t used = 0;
            for (int i = 0; i < count && i < 24; ++i) {
                String name = WiFi.SSID(i);
                for (size_t j = 0; j < name.length(); ++j) {
                    if (name[j] == '\n' || name[j] == '\r') name[j] = ' ';
                }
                if (name.length() == 0) name = "(ซ่อนชื่อเครือข่าย)";
                const int written = snprintf(options + used, sizeof(options) - used, "%s%s",
                                             used == 0 ? "" : "\n", name.c_str());
                if (written < 0 || static_cast<size_t>(written) >= sizeof(options) - used) break;
                used += static_cast<size_t>(written);
            }
            lv_dropdown_set_options(gNetworks, used ? options : "ไม่พบเครือข่าย");
            if (used) {
                lv_dropdown_set_selected(gNetworks, 0);
                char firstSsid[33] = {};
                lv_dropdown_get_selected_str(gNetworks, firstSsid, sizeof(firstSsid));
                if (firstSsid[0] != '\0' && strcmp(firstSsid, "(ซ่อนชื่อเครือข่าย)") != 0) lv_textarea_set_text(gSsid, firstSsid);
            }
            WiFi.scanDelete();
            gScanning = false;
            ui_memory_record("WiFi runtime", gWifiFreeBefore, ESP.getFreeHeap());
            gScanMessage = true;
            lv_label_set_text_fmt(gStatus, used ? "พบ %d เครือข่าย กดรายการเพื่อเลือก" : "ไม่พบเครือข่าย WiFi 2.4 GHz", count);
            strlcpy(gLastStatus, "ยังไม่ได้เชื่อมต่อ WiFi", sizeof(gLastStatus));
        } else if (count == WIFI_SCAN_FAILED) {
            gScanning = false;
            gScanMessage = true;
            lv_label_set_text_fmt(gStatus, "สแกนไม่สำเร็จ (WiFi status %d)", static_cast<int>(WiFi.status()));
        } else if (millis() - gScanStarted > 15000) {
            WiFi.scanDelete();
            gScanning = false;
            gScanMessage = true;
            lv_label_set_text(gStatus, "สแกนหมดเวลา ลองกดสแกนอีกครั้ง");
        }
    }

    if (WiFi.status() == WL_CONNECTED) {
        gConnecting = false;
        if (gWifiBaselineSet) ui_memory_record("WiFi runtime", gWifiFreeBefore, ESP.getFreeHeap());
        if (gPendingSave && gPrefsReady) {
            gWifiPrefs.putString("ssid", lv_textarea_get_text(gSsid));
            gWifiPrefs.putString("pass", lv_textarea_get_text(gPassword));
            gPendingSave = false;
        }
        const String ip = WiFi.localIP().toString();
        const String status = String("เชื่อมต่อแล้ว: ") + WiFi.SSID() + "\nIP " + ip + "   สัญญาณ " + WiFi.RSSI() + " dBm";
        if (status != gLastStatus) {
            strlcpy(gLastStatus, status.c_str(), sizeof(gLastStatus));
            lv_label_set_text(gStatus, gLastStatus);
        }
    } else if (gConnecting && millis() - gConnectStarted > 25000) {
        gConnecting = false;
        lv_label_set_text(gStatus, "เชื่อมต่อไม่สำเร็จ ตรวจรหัสผ่านหรือสัญญาณ");
    } else if (!gConnecting && !gScanning && !gScanMessage && WiFi.status() != WL_CONNECTED) {
        const char *status = "ยังไม่ได้เชื่อมต่อ WiFi";
        if (strcmp(status, gLastStatus) != 0) {
            strlcpy(gLastStatus, status, sizeof(gLastStatus));
            lv_label_set_text(gStatus, status);
        }
    }
}
}

void ui_wifi_tab(lv_obj_t *tab)
{
    lv_obj_t *card = ui_card(tab, "เชื่อมต่อ WiFi");
    gStatus = ui_label(card, "ยังไม่ได้เชื่อมต่อ WiFi");

    gNetworks = lv_dropdown_create(card);
    lv_obj_set_width(gNetworks, LV_PCT(100));
    lv_dropdown_set_options(gNetworks, "กดสแกนเพื่อค้นหา");
    lv_obj_add_event_cb(gNetworks, chooseNetwork, LV_EVENT_VALUE_CHANGED, nullptr);

    gSsid = lv_textarea_create(card);
    lv_obj_set_width(gSsid, LV_PCT(100));
    lv_textarea_set_one_line(gSsid, true);
    lv_textarea_set_max_length(gSsid, 32);
    lv_textarea_set_placeholder_text(gSsid, "ชื่อ WiFi (SSID)");
    lv_obj_add_event_cb(gSsid, showKeyboard, LV_EVENT_FOCUSED, nullptr);

    gPassword = lv_textarea_create(card);
    lv_obj_set_width(gPassword, LV_PCT(100));
    lv_textarea_set_one_line(gPassword, true);
    lv_textarea_set_password_mode(gPassword, true);
    lv_textarea_set_max_length(gPassword, 64);
    lv_textarea_set_placeholder_text(gPassword, "รหัสผ่าน WiFi");
    lv_obj_add_event_cb(gPassword, showKeyboard, LV_EVENT_FOCUSED, nullptr);

    lv_obj_t *buttons = ui_row(card);
    ui_btn(buttons, "สแกน", scanNetworks);
    ui_btn(buttons, "เชื่อมต่อ", connectNetwork);
    ui_btn(buttons, "ตัดการเชื่อมต่อ", disconnectNetwork);
    ui_btn(buttons, "ลืม WiFi", forgetNetwork);
    ui_label(card, "บันทึก SSID/รหัสผ่านในเครื่องเมื่อเชื่อมต่อสำเร็จ กด ลืม WiFi เพื่อลบ", nullptr,
             lv_palette_lighten(LV_PALETTE_GREY, 2));
    ui_label(card, "ESP32 รุ่นนี้ค้นหาเครือข่าย WiFi 2.4 GHz เท่านั้น", nullptr,
             lv_palette_lighten(LV_PALETTE_GREY, 2));

    gKeyboard = lv_keyboard_create(lv_layer_top());
    lv_obj_set_size(gKeyboard, UI_W, 145);
    lv_obj_align(gKeyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_keyboard_set_mode(gKeyboard, LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_obj_add_event_cb(gKeyboard, keyboardEvent, LV_EVENT_READY, nullptr);
    lv_obj_add_event_cb(gKeyboard, keyboardEvent, LV_EVENT_CANCEL, nullptr);
    lv_obj_add_flag(gKeyboard, LV_OBJ_FLAG_HIDDEN);
    gScanning = false;
    gConnecting = false;
    gScanMessage = false;
    gLastStatus[0] = '\0';
    gPendingSave = false;
    gPrefsReady = gWifiPrefs.begin("wificfg", false);
    if (gPrefsReady) {
        const String savedSsid = gWifiPrefs.getString("ssid", "");
        const String savedPassword = gWifiPrefs.getString("pass", "");
        if (savedSsid.length() > 0) {
            lv_textarea_set_text(gSsid, savedSsid.c_str());
            lv_textarea_set_text(gPassword, savedPassword.c_str());
            gWifiFreeBefore = ESP.getFreeHeap();
            gWifiBaselineSet = true;
            WiFi.mode(WIFI_STA);
            WiFi.setSleep(false);
            WiFi.setAutoReconnect(true);
            WiFi.persistent(false);
            WiFi.begin(savedSsid.c_str(), savedPassword.c_str());
            gConnecting = true;
            gConnectStarted = millis();
            lv_label_set_text(gStatus, "กำลังเชื่อมต่อ WiFi ที่บันทึกไว้...");
        }
    }
    lv_timer_create(tick, 500, nullptr);
}
