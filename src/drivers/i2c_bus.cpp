#include "i2c_bus.h"
#include "pins.h"

namespace noc {

SemaphoreHandle_t I2cBus::mutex_ = nullptr;
bool I2cBus::muxPresent_ = false;

void I2cBus::init() {
    if (mutex_ == nullptr) {
        mutex_ = xSemaphoreCreateMutex();
    }
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_CLOCK_HZ);
    Wire.setTimeOut(25);

    if (lock(100)) {
        muxPresent_ = probe(I2C_ADDR_TCA9548A, false);
        if (muxPresent_) {
            disableMux();
        }
        unlock();
    }
}

bool I2cBus::lock(uint32_t timeoutMs) {
    if (!mutex_) return false;
    return xSemaphoreTake(mutex_, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

void I2cBus::unlock() {
    if (mutex_) {
        xSemaphoreGive(mutex_);
    }
}

bool I2cBus::probe(uint8_t addr, bool acquireLock) {
    if (acquireLock && !lock(50)) return false;
    Wire.beginTransmission(addr);
    uint8_t err = Wire.endTransmission();
    if (acquireLock) unlock();
    return err == 0;
}

bool I2cBus::selectMuxChannel(uint8_t ch) {
    if (ch > 7) return false;
    Wire.beginTransmission(I2C_ADDR_TCA9548A);
    Wire.write(static_cast<uint8_t>(1U << ch));
    bool ok = (Wire.endTransmission() == 0);
    muxPresent_ = ok;
    return ok;
}

bool I2cBus::disableMux() {
    Wire.beginTransmission(I2C_ADDR_TCA9548A);
    Wire.write(static_cast<uint8_t>(0x00));
    return (Wire.endTransmission() == 0);
}

bool I2cBus::isMuxPresent() {
    return muxPresent_;
}

} // namespace noc
