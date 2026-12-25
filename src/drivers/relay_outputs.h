#pragma once

#include "noc_types.h"

namespace noc {

// Manages the 4-Channel 5V Optocoupler Relay Module:
// Ch 1 (idx 0): Flowmeter Comm-Loss / System Fault Alarm
// Ch 2 (idx 1): High Water Cut (HI-WC) Alarm with hysteresis & delay
// Ch 3 (idx 2): Volumetric Oil Pulse Output (non-blocking fixed pulse width)
// Ch 4 (idx 3): Spare / Auxiliary control
class RelayOutputs {
public:
    void init();

    // Evaluates alarms, manages volumetric pulse timer, and drives GPIOs
    void update(const NocConfig& cfg,
                ProcessData& proc,
                TotalizerData& tot,
                double& pulseVolumeAccumM3,
                uint32_t nowMs);

    void toggleSpare();
    void setSpare(bool on);

private:
    bool hiWcLatched_ = false;
    uint32_t hiWcTripStartMs_ = 0;

    bool pulseActive_ = false;
    uint32_t pulseEndMs_ = 0;
    uint32_t queuedPulses_ = 0;
    uint32_t pulseCooldownEndMs_ = 0;

    bool spareState_ = false;

    void writeChannel(uint8_t idx, bool energized);
};

} // namespace noc
