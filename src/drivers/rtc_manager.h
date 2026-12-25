#pragma once

#include <stdint.h>
#include <RTClib.h>

namespace noc {

class RtcManager {
public:
    bool init();
    bool isOk() const { return ok_; }
    bool lostPower() const { return lostPower_; }

    uint32_t getUnixTime();
    float getTemperatureC();
    bool setDateTime(uint16_t year, uint8_t month, uint8_t day,
                     uint8_t hour, uint8_t minute, uint8_t second);

    static void formatTimestamp(uint32_t unixTime, char* buf, size_t bufLen);

private:
    RTC_DS3231 rtc_;
    bool ok_ = false;
    bool lostPower_ = false;
    uint32_t fallbackBaseMillis_ = 0;
};

} // namespace noc
