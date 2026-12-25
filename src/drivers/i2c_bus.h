#pragma once

#include <stdint.h>
#include <Wire.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace noc {

class I2cBus {
public:
    static void init();
    static bool lock(uint32_t timeoutMs = 50);
    static void unlock();

    // Probes a 7-bit I2C address (assumes caller holds lock or acquires if lockFirst=true)
    static bool probe(uint8_t addr, bool acquireLock = true);

    // Selects a single channel (0..7) on TCA9548A at I2C_ADDR_TCA9548A (caller holds lock)
    static bool selectMuxChannel(uint8_t ch);
    static bool disableMux();
    static bool isMuxPresent();

private:
    static SemaphoreHandle_t mutex_;
    static bool muxPresent_;
};

} // namespace noc
