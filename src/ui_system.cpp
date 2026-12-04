#include <esp_chip_info.h>
#include <esp_heap_caps.h>
#include <SPIFFS.h>

#include "app_config.h"
#include "hal.h"
#include "ui.h"

// =====================================================================
//  แท็บ "ระบบ": ข้อมูลบอร์ด/หน่วยความจำ/เซนเซอร์แสง และคำสั่ง Serial
// =====================================================================

namespace {

lv_obj_t *gLive;
lv_obj_t *gHeapBreakdown;
lv_timer_t *gTimer = nullptr;
bool gFsReady = false;

void onPageDelete(lv_event_t *)
{
    if (gTimer != nullptr) {
        lv_timer_del(gTimer);
        gTimer = nullptr;
    }
}

void tick(lv_timer_t *)
{
    const uint32_t s = millis() / 1000;
    const unsigned fsTotalKb = gFsReady ? static_cast<unsigned>(SPIFFS.totalBytes() / 1024) : 0;
    const unsigned fsFreeKb = gFsReady ? static_cast<unsigned>((SPIFFS.totalBytes() - SPIFFS.usedBytes()) / 1024) : 0;
    const unsigned largestHeapKb = static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) / 1024);
    const int chipTemp10 = static_cast<int>(temperatureRead() * 10.0f + 0.5f);
    lv_label_set_text_fmt(gLive, "เปิดเครื่องมา %lu:%02lu:%02lu\nheap ว่าง %u KB (ต่ำสุด %u KB)\nheap ก้อนใหญ่สุด %u KB\nFlash โปรแกรมว่าง %u KB\nSPIFFS ว่าง %u/%u KB\nอุณหภูมิในชิป ESP32 %d.%d°C (โดยประมาณ)\nแสง LDR ดิบ %d (ยิ่งสว่างยิ่งต่ำ)\nไฟหลังจอ %d%%   เสียง %s",
                          static_cast<unsigned long>(s / 3600), static_cast<unsigned long>((s / 60) % 60), static_cast<unsigned long>(s % 60),
                          static_cast<unsigned>(ESP.getFreeHeap() / 1024), static_cast<unsigned>(ESP.getMinFreeHeap() / 1024),
                          largestHeapKb, static_cast<unsigned>(ESP.getFreeSketchSpace() / 1024), fsFreeKb, fsTotalKb,
                          chipTemp10 / 10, abs(chipTemp10 % 10), hal::ldrRaw(),
                          hal::backlight(), hal::VOLUME_NAMES[hal::soundVolume()]);
    char report[320];
    ui_memory_report(report, sizeof(report));
    lv_label_set_text(gHeapBreakdown, report[0] ? report : "กำลังเก็บข้อมูล...");
}

}  // namespace

void ui_system_tab(lv_obj_t *tab)
{
    lv_obj_add_event_cb(tab, onPageDelete, LV_EVENT_DELETE, nullptr);
    if (!gFsReady) gFsReady = SPIFFS.begin(false); // mount existing partition; never format user data
    lv_obj_t *card = ui_card(tab, "บอร์ด");
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    char buf[256];
    snprintf(buf, sizeof(buf), "%s %s\nชิป %s rev %d  %d คอร์  %lu MHz\nflash %u MB  โปรแกรม %u KB\nจอ %s 480x320  LVGL %d.%d.%d\nเริ่มทำงานเพราะ: %s",
             app::APP_NAME, app::FW_VERSION, ESP.getChipModel(), chip.revision, chip.cores, static_cast<unsigned long>(ESP.getCpuFreqMHz()),
             static_cast<unsigned>(ESP.getFlashChipSize() / (1024 * 1024)), static_cast<unsigned>(ESP.getSketchSize() / 1024), hal::displayDriverName(),
             LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR, LVGL_VERSION_PATCH, hal::resetReasonText());
    ui_label(card, buf);

    card = ui_card(tab, "สถานะ");
    gLive = ui_label(card, "");

    card = ui_card(tab, "Heap ที่ใช้สร้างหน้าจอ");
    gHeapBreakdown = ui_label(card, "กำลังเก็บข้อมูล...");
    ui_label(card, "เป็นค่าประมาณจาก heap ก่อน/หลังสร้างแต่ละหน้า; WiFi วัดเพิ่มหลังเริ่มทำงาน",
             nullptr, lv_palette_lighten(LV_PALETTE_GREY, 2));

    card = ui_card(tab, "คำสั่ง Serial (115200)");
    ui_label(card,
             "h ช่วยเหลือ   i สถานะ\nc calibrate จอสัมผัส   k ค่า calibrate\nd ค่าจอ   r รีเซ็ตค่าจอ\nt พิมพ์ค่าดิบจอสัมผัส (เปิด/ปิด)\nl ทดสอบ LED   s ทดสอบเสียง",
             nullptr, lv_palette_lighten(LV_PALETTE_GREY, 2));
    ui_label(card, "SPIFFS คือพื้นที่เก็บไฟล์ใน Flash; อุณหภูมิเป็นค่าภายในชิป ไม่ใช่อุณหภูมิรอบบอร์ด",
             nullptr, lv_palette_lighten(LV_PALETTE_GREY, 2));
    ui_label(card, "จอเพี้ยนจนใช้ไม่ได้: กดปุ่ม BOOT\nค้าง 1 วินาที = รีเซ็ตค่าจอ", nullptr, lv_palette_main(LV_PALETTE_AMBER));

    gTimer = lv_timer_create(tick, 1000, nullptr);
    tick(nullptr);
}
