#include "system_state.h"
#include <string.h>

namespace noc {

SystemState g_state;

void SystemState::init() {
    if (mutex_ == nullptr) {
        mutex_ = xSemaphoreCreateMutex();
    }
    memset(&proc_, 0, sizeof(proc_));
    memset(&tot_, 0, sizeof(tot_));
    memset(events_, 0, sizeof(events_));
    eventHead_ = 0;
    eventCount_ = 0;
}

void SystemState::getConfig(NocConfig& out) const {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        out = cfg_;
        xSemaphoreGive(mutex_);
    }
}

void SystemState::setConfig(const NocConfig& in) {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        cfg_ = in;
        xSemaphoreGive(mutex_);
    }
}

void SystemState::getProcess(ProcessData& out) const {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        out = proc_;
        xSemaphoreGive(mutex_);
    }
}

void SystemState::setProcess(const ProcessData& in) {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        proc_ = in;
        xSemaphoreGive(mutex_);
    }
}

void SystemState::getTotalizer(TotalizerData& out) const {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        out = tot_;
        xSemaphoreGive(mutex_);
    }
}

void SystemState::setTotalizer(const TotalizerData& in) {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        tot_ = in;
        xSemaphoreGive(mutex_);
    }
}

void SystemState::updateMeterInputs(float rawFlow,
                                    float densityKgM3,
                                    float temperatureC,
                                    bool commOk,
                                    uint32_t rxTimestampMs,
                                    uint32_t okCount,
                                    uint32_t errCount) {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        if (commOk) {
            proc_.rawMeterFlow    = rawFlow;
            proc_.densityKgM3     = densityKgM3;
            proc_.temperatureC    = temperatureC;
            proc_.lastMeterRxMs   = rxTimestampMs;
            proc_.flowmeterOnline = true;
        } else {
            proc_.flowmeterOnline = false;
        }
        proc_.masterPollOkCount  = okCount;
        proc_.masterPollErrCount = errCount;
        xSemaphoreGive(mutex_);
    }
}

void SystemState::updateSimInputs(float rawFlow, float densityKgM3, float tempC) {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        cfg_.simRawFlow     = rawFlow;
        cfg_.simDensityKgM3 = densityKgM3;
        cfg_.simTempC       = tempC;
        xSemaphoreGive(mutex_);
    }
}

void SystemState::pushEvent(uint8_t eventCode, uint16_t faultMask, float waterCutPct, uint32_t unixTime) {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        events_[eventHead_] = { unixTime, faultMask, eventCode, waterCutPct };
        eventHead_ = (eventHead_ + 1) % MAX_EVENT_LOG;
        if (eventCount_ < MAX_EVENT_LOG) {
            eventCount_++;
        }
        xSemaphoreGive(mutex_);
    }
}

size_t SystemState::getEvents(EventLogEntry* outBuf, size_t maxEntries) const {
    size_t copied = 0;
    if (!outBuf || maxEntries == 0) return 0;
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) {
        const size_t n = (eventCount_ < maxEntries) ? eventCount_ : maxEntries;
        for (size_t i = 0; i < n; ++i) {
            size_t idx = (eventHead_ + MAX_EVENT_LOG - 1 - i) % MAX_EVENT_LOG;
            outBuf[i] = events_[idx];
        }
        copied = n;
        xSemaphoreGive(mutex_);
    }
    return copied;
}

void SystemState::requestResetShiftTotals() {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) { flagResetShift_ = true; xSemaphoreGive(mutex_); }
}
void SystemState::requestResetAllTotals() {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) { flagResetAll_ = true; xSemaphoreGive(mutex_); }
}
void SystemState::requestSpareRelayToggle() {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) { flagToggleSpare_ = true; xSemaphoreGive(mutex_); }
}
void SystemState::requestConfigBackup() {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) { flagCfgBackup_ = true; xSemaphoreGive(mutex_); }
}
void SystemState::requestConfigRestore() {
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) { flagCfgRestore_ = true; xSemaphoreGive(mutex_); }
}

bool SystemState::consumeResetShiftTotals() {
    bool res = false;
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) { res = flagResetShift_; flagResetShift_ = false; xSemaphoreGive(mutex_); }
    return res;
}
bool SystemState::consumeResetAllTotals() {
    bool res = false;
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) { res = flagResetAll_; flagResetAll_ = false; xSemaphoreGive(mutex_); }
    return res;
}
bool SystemState::consumeSpareRelayToggle() {
    bool res = false;
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) { res = flagToggleSpare_; flagToggleSpare_ = false; xSemaphoreGive(mutex_); }
    return res;
}
bool SystemState::consumeConfigBackup() {
    bool res = false;
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) { res = flagCfgBackup_; flagCfgBackup_ = false; xSemaphoreGive(mutex_); }
    return res;
}
bool SystemState::consumeConfigRestore() {
    bool res = false;
    if (mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE) { res = flagCfgRestore_; flagCfgRestore_ = false; xSemaphoreGive(mutex_); }
    return res;
}

} // namespace noc
