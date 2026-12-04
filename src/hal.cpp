#include "hal.h"

#include <esp_system.h>
#include <Wire.h>

#include "app_config.h"
#include "board_config.h"

namespace hal {

namespace {
Preferences gPrefs;
esp_reset_reason_t gReset = ESP_RST_UNKNOWN;
}  // namespace

Preferences &prefs()
{
    return gPrefs;
}

void begin()
{
    gReset = esp_reset_reason();
    gPrefs.begin(app::NVS_NAMESPACE, false);
    pinMode(cyd::BOOT_BUTTON_PIN, INPUT_PULLUP);
    Wire.begin(cyd::I2C_PIN_SDA, cyd::I2C_PIN_SCL);
    Wire.setClock(400000);
    pcfBegin();
    ads1115Begin();
}

const char *resetReasonText()
{
    switch (gReset) {
        case ESP_RST_POWERON: return "POWER ON";
        case ESP_RST_EXT: return "EXT PIN";
        case ESP_RST_SW: return "SOFTWARE";
        case ESP_RST_PANIC: return "PANIC (crash)";
        case ESP_RST_INT_WDT: return "INT WATCHDOG";
        case ESP_RST_TASK_WDT: return "TASK WATCHDOG";
        case ESP_RST_WDT: return "WATCHDOG";
        case ESP_RST_BROWNOUT: return "BROWNOUT (power dip)";
        default: return "UNKNOWN";
    }
}

int ldrRaw()
{
    long sum = 0;
    for (int i = 0; i < 8; i++) sum += analogRead(cyd::LDR_PIN);
    return static_cast<int>(sum / 8);
}

BatteryReading batteryRead()
{
    BatteryReading b;
    if (!app::BATTERY_ADC_ENABLED) return b;
    int16_t raw = 0;
    if (!ads1115Read(app::BATTERY_ADC_CHANNEL, raw, b.adcVolts)) return b;
    b.raw = raw;
    b.volts = b.adcVolts * app::BATTERY_DIVIDER_RATIO;
    b.valid = b.raw > 8 && b.adcVolts > 0.05f && b.volts < 5.0f;
    if (b.valid) {
        float p = (b.volts - app::BATTERY_EMPTY_V) * 100.0f / (app::BATTERY_FULL_V - app::BATTERY_EMPTY_V);
        if (p < 0) p = 0;
        if (p > 100) p = 100;
        b.percent = static_cast<uint8_t>(p + 0.5f);
    }
    return b;
}

}  // namespace hal
