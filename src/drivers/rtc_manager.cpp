#include "rtc_manager.h"
#include "i2c_bus.h"
#include <stdio.h>
#include <time.h>

namespace noc {

bool RtcManager::init() {
    fallbackBaseMillis_ = millis();
    if (!I2cBus::lock(100)) return false;
    if (I2cBus::isMuxPresent()) {
        I2cBus::disableMux();
    }
    ok_ = rtc_.begin(&Wire);
    if (ok_) {
        lostPower_ = rtc_.lostPower();
        if (lostPower_) {
            // Set compile time as sensible fallback if CR2032 was replaced
            rtc_.adjust(DateTime(F(__DATE__), F(__TIME__)));
        }
    }
    I2cBus::unlock();
    return ok_;
}

uint32_t RtcManager::getUnixTime() {
    if (!ok_) {
        // Monotonic fallback seconds from build epoch if DS3231 is disconnected on bench
        return 1766600000UL + ((millis() - fallbackBaseMillis_) / 1000UL);
    }
    uint32_t ts = 0;
    if (I2cBus::lock(50)) {
        ts = rtc_.now().unixtime();
        I2cBus::unlock();
    }
    return ts;
}

float RtcManager::getTemperatureC() {
    if (!ok_) return 25.0f;
    float t = 25.0f;
    if (I2cBus::lock(50)) {
        t = rtc_.getTemperature();
        I2cBus::unlock();
    }
    return t;
}

bool RtcManager::setDateTime(uint16_t year, uint8_t month, uint8_t day,
                             uint8_t hour, uint8_t minute, uint8_t second) {
    if (!ok_) return false;
    bool res = false;
    if (I2cBus::lock(100)) {
        rtc_.adjust(DateTime(year, month, day, hour, minute, second));
        lostPower_ = false;
        res = true;
        I2cBus::unlock();
    }
    return res;
}

void RtcManager::formatTimestamp(uint32_t unixTime, char* buf, size_t bufLen) {
    if (!buf || bufLen == 0) return;
    DateTime dt(unixTime);
    snprintf(buf, bufLen, "%04u-%02u-%02u %02u:%02u:%02u",
             dt.year(), dt.month(), dt.day(),
             dt.hour(), dt.minute(), dt.second());
}

} // namespace noc
