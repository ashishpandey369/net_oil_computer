#pragma once

#include "noc_types.h"

namespace noc {

// Drives 4 isolated 4-20 mA output loops via a TCA9548A I2C multiplexer (0x70)
// routing commands to 4x MCP4725 12-bit DACs (0x60 on mux channels 0..3).
class AnalogOutputs {
public:
    bool init();
    bool isAllOk() const { return allOk_; }
    bool isChannelOk(uint8_t ch) const { return (ch < 4) ? chOk_[ch] : false; }

    // Scales live process variables to 0..5V (0..4095 counts) -> 4..20 mA
    bool update(const NocConfig& cfg, ProcessData& proc);

    // Direct test helper (writes fixed mA between 4.0 and 20.0 to a single channel)
    bool writeMilliamps(uint8_t ch, float mA, uint16_t* outCounts = nullptr);

    static float selectVariableValue(AnalogOutputVar var, const ProcessData& proc);

private:
    bool allOk_ = false;
    bool chOk_[4] = {false, false, false, false};

    bool writeMcp4725(uint8_t muxCh, uint16_t counts12Bit);
};

} // namespace noc
