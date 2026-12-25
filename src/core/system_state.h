#pragma once

#include "noc_types.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace noc {

class SystemState {
public:
    static constexpr size_t MAX_EVENT_LOG = 24;

    void init();

    // Thread-safe snapshots & updates
    void getConfig(NocConfig& out) const;
    void setConfig(const NocConfig& in);

    void getProcess(ProcessData& out) const;
    void setProcess(const ProcessData& in);

    void getTotalizer(TotalizerData& out) const;
    void setTotalizer(const TotalizerData& in);

    // Called by CommTask (Core 0) when new flowmeter readings arrive
    void updateMeterInputs(float rawFlow,
                           float densityKgM3,
                           float temperatureC,
                           bool commOk,
                           uint32_t rxTimestampMs,
                           uint32_t okCount,
                           uint32_t errCount);

    // Called by UI / CLI to adjust simulator inputs safely
    void updateSimInputs(float rawFlow, float densityKgM3, float tempC);

    // Event ring buffer
    void pushEvent(uint8_t eventCode, uint16_t faultMask, float waterCutPct, uint32_t unixTime);
    size_t getEvents(EventLogEntry* outBuf, size_t maxEntries) const;

    // Pending actions requested from UI or Serial CLI
    void requestResetShiftTotals();
    void requestResetAllTotals();
    void requestSpareRelayToggle();
    void requestConfigBackup();
    void requestConfigRestore();

    bool consumeResetShiftTotals();
    bool consumeResetAllTotals();
    bool consumeSpareRelayToggle();
    bool consumeConfigBackup();
    bool consumeConfigRestore();

private:
    mutable SemaphoreHandle_t mutex_ = nullptr;
    NocConfig cfg_{};
    ProcessData proc_{};
    TotalizerData tot_{};

    EventLogEntry events_[MAX_EVENT_LOG]{};
    size_t eventHead_ = 0;
    size_t eventCount_ = 0;

    bool flagResetShift_   = false;
    bool flagResetAll_     = false;
    bool flagToggleSpare_  = false;
    bool flagCfgBackup_    = false;
    bool flagCfgRestore_   = false;
};

extern SystemState g_state;

} // namespace noc
