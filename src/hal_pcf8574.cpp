#include "hal.h"

#include <Wire.h>

#include "app_config.h"

namespace hal {
namespace {
uint8_t gOutputs = 0x0F;  // HIGH = LED off; LOW = sink current and illuminate
bool gPresent = false;

bool writePort(uint8_t value)
{
    Wire.beginTransmission(app::PCF8574_ADDRESS);
    Wire.write(value);
    const bool ok = Wire.endTransmission() == 0;
    gPresent = ok;
    return ok;
}
}  // namespace

void pcfBegin()
{
    gOutputs = 0x0F;
    // P4-P7 must be written HIGH to act as quasi-bidirectional inputs.
    gPresent = writePort(0xFF);
    Serial.printf("[PCF8574] address=0x%02X %s, P0-P3=OUTPUT(off), P4-P7=INPUT(high)\n",
                  app::PCF8574_ADDRESS, gPresent ? "ready" : "not found");
}

bool pcfPresent() { return gPresent; }

bool pcfSetLed(uint8_t index, bool on)
{
    if (index >= 4) return false;
    const uint8_t previous = gOutputs;
    const uint8_t mask = static_cast<uint8_t>(1U << index);
    if (on) gOutputs &= static_cast<uint8_t>(~mask);
    else gOutputs |= mask;
    if (writePort(static_cast<uint8_t>(0xF0 | gOutputs))) return true;
    gOutputs = previous;
    return false;
}

bool pcfLed(uint8_t index)
{
    return index < 4 && !(gOutputs & (1U << index));
}

bool pcfReadInputs(uint8_t &levels)
{
    // Reassert HIGH on every input before requesting the quasi-bidirectional port.
    if (!writePort(static_cast<uint8_t>(0xF0 | gOutputs))) return false;
    const uint8_t count = Wire.requestFrom(static_cast<uint8_t>(app::PCF8574_ADDRESS), static_cast<uint8_t>(1));
    if (count != 1 || !Wire.available()) {
        gPresent = false;
        return false;
    }
    levels = Wire.read();
    gPresent = true;
    return true;
}
}  // namespace hal
