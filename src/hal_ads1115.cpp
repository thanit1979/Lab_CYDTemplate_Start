#include "hal.h"

#include <Wire.h>

#include "app_config.h"

namespace hal {
namespace {
constexpr uint8_t REG_CONVERSION = 0x00;
constexpr uint8_t REG_CONFIG = 0x01;
bool gAdsPresent = false;

bool writeRegister(uint8_t reg, uint16_t value)
{
    Wire.beginTransmission(app::ADS1115_ADDRESS);
    Wire.write(reg);
    Wire.write(static_cast<uint8_t>(value >> 8));
    Wire.write(static_cast<uint8_t>(value));
    return Wire.endTransmission() == 0;
}

bool readRegister(uint8_t reg, uint16_t &value)
{
    Wire.beginTransmission(app::ADS1115_ADDRESS);
    Wire.write(reg);
    // Use a STOP between register-pointer write and read. This is supported
    // by ADS1115 modules/clones that mishandle an ESP32 repeated-start read.
    if (Wire.endTransmission() != 0) return false;
    if (Wire.requestFrom(static_cast<uint8_t>(app::ADS1115_ADDRESS), static_cast<uint8_t>(2)) != 2) return false;
    value = static_cast<uint16_t>(Wire.read()) << 8;
    value |= static_cast<uint8_t>(Wire.read());
    return true;
}
}  // namespace

void ads1115Begin()
{
    uint16_t config = 0;
    gAdsPresent = readRegister(REG_CONFIG, config);
    Serial.printf("[ADS1115] address=0x%02X %s, A0-A3 single-ended, range=+/-6.144V\n",
                  app::ADS1115_ADDRESS, gAdsPresent ? "ready" : "not found");
}

bool ads1115Present() { return gAdsPresent; }

bool ads1115Read(uint8_t channel, int16_t &raw, float &volts)
{
    if (channel > 3) return false;
    // OS=start, MUX=100..111 (A0..A3 vs GND), PGA=000 (+/-6.144V),
    // single-shot, 128 SPS, comparator disabled.
    const uint16_t config = static_cast<uint16_t>(0xC183 | ((4U + channel) << 12));
    if (!writeRegister(REG_CONFIG, config)) {
        gAdsPresent = false;
        return false;
    }
    // Wait for OS=1 (conversion ready); a fixed delay can read the prior
    // conversion on slower buses or when another I2C device held the bus.
    bool ready = false;
    for (uint8_t attempt = 0; attempt < 20; ++attempt) {
        uint16_t status = 0;
        if (!readRegister(REG_CONFIG, status)) {
            gAdsPresent = false;
            return false;
        }
        if (status & 0x8000) {
            ready = true;
            break;
        }
        delay(1);
    }
    if (!ready) return false;
    uint16_t value = 0;
    if (!readRegister(REG_CONVERSION, value)) {
        gAdsPresent = false;
        return false;
    }
    raw = static_cast<int16_t>(value);
    volts = static_cast<float>(raw) * (6.144f / 32768.0f);
    gAdsPresent = true;
    return true;
}
}  // namespace hal
