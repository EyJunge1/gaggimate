// c++ -std=c++17 -Itest/i2c test/i2c/checked_reads.cpp -o .pio/i2c && .pio/i2c
#include "../../lib/overrides/src/MCP4725.cpp"
#include "../../lib/overrides/src/PCA9634/PCA9634.cpp"
#include <cassert>
int main() {
    SoftWire bus;
    PCA9634 led(0x20, &bus);
    bus.bytes[0] = 0xAA;
    bus.shortLength = 1;
    assert(led.setLedDriverMode(1, PCA963X_LEDON) == PCA963X_ERR_I2C);
    assert(led.lastError() == PCA963X_ERR_I2C);
    assert(!led.enableAllCall());
    bus.shortLength = 0;
    bus.nack = true;
    assert(led.setLedDriverMode(1, PCA963X_LEDON) == PCA963X_ERR_I2C);
    assert(bus.writes == 0);
    bus.nack = false;
    assert(led.setLedDriverMode(1, PCA963X_LEDON) == PCA963X_OK);
    assert(bus.writes == 1 && bus.tx.at(1) == 0xA6);
    bus.failWrite = true;
    assert(led.setLedDriverMode(1, PCA963X_LEDON) == PCA963X_ERR_I2C);

    SoftWire wire;
    MCP4725 dac(0x60, &wire);
    assert(dac.begin() && dac.getValue() == 0x123 && dac.readEEPROM() == 0x456);
    wire.bytes[0] = 0;
    clockMs = UINT32_MAX - 50;
    assert(dac.writeDAC(4) == MCP4725_REG_ERROR && clockMs == 49);
    assert(dac.readDAC() == UINT16_MAX && wire.writes == 0);
    wire.bytes[0] = 0x80;
    wire.nack = true;
    assert(!dac.ready() && dac.readEEPROM() == UINT16_MAX);
    assert(dac.writeDAC(4) == MCP4725_REG_ERROR && wire.writes == 0);
    wire.nack = false;
    wire.shortLength = 1;
    assert(!dac.ready() && dac.readPowerDownModeDAC() == UINT8_MAX);
    wire.shortLength = 3;
    assert(!dac.begin() && dac.getValue() == 0x123);
    assert(dac.powerOnReset() == MCP4725_REG_ERROR && dac.getValue() == 0x123);
    wire.shortLength = 4;
    assert(dac.readPowerDownModeEEPROM() == UINT8_MAX);
    wire.shortLength = 5;
    assert(dac.readEEPROM() == UINT16_MAX);
    wire.shortLength = 0;
    wire.bytes[2] = -1;
    assert(dac.readDAC() == UINT16_MAX);
    wire.bytes[2] = 0;
    assert(dac.writeDAC(4) == MCP4725_OK && dac.getValue() == 4);
}
