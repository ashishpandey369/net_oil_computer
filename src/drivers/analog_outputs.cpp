#include "analog_outputs.h"
#include "i2c_bus.h"
#include "pins.h"
#include <math.h>

namespace noc {

bool AnalogOutputs::init() {
    if (!I2cBus::lock(100)) return false;
    bool muxOk = I2cBus::isMuxPresent() || I2cBus::probe(I2C_ADDR_TCA9548A, false);
    allOk_ = muxOk;
    for (uint8_t ch = 0; ch < 4; ++ch) {
        if (muxOk && I2cBus::selectMuxChannel(ch)) {
            chOk_[ch] = I2cBus::probe(I2C_ADDR_MCP4725, false);
        } else {
            chOk_[ch] = false;
        }
        if (!chOk_[ch]) {
            allOk_ = false;
        }
    }
    if (muxOk) {
        I2cBus::disableMux();
    }
    I2cBus::unlock();
    return allOk_;
}

float AnalogOutputs::selectVariableValue(AnalogOutputVar var, const ProcessData& proc) {
    switch (var) {
        case AnalogOutputVar::NET_OIL_FLOW:  return proc.netOilFlowM3h;
        case AnalogOutputVar::WATER_CUT_PCT: return proc.waterCutPct;
        case AnalogOutputVar::GROSS_FLOW:    return proc.grossFlowM3h;
        case AnalogOutputVar::WATER_FLOW:    return proc.waterFlowM3h;
        case AnalogOutputVar::DENSITY:       return proc.densityKgM3;
        case AnalogOutputVar::TEMPERATURE:   return proc.temperatureC;
        default:                             return 0.0f;
    }
}

bool AnalogOutputs::writeMcp4725(uint8_t muxCh, uint16_t counts12Bit) {
    if (muxCh >= 4) return false;
    if (counts12Bit > 4095) counts12Bit = 4095;

    if (!I2cBus::lock(30)) return false;
    bool ok = false;
    if (I2cBus::selectMuxChannel(muxCh)) {
        // MCP4725 "Write DAC Register" (0x40) — volatile, zero EEPROM wear
        Wire.beginTransmission(I2C_ADDR_MCP4725);
        Wire.write(0x40);
        Wire.write(static_cast<uint8_t>((counts12Bit >> 4) & 0xFF));
        Wire.write(static_cast<uint8_t>((counts12Bit & 0x0F) << 4));
        ok = (Wire.endTransmission() == 0);
        I2cBus::disableMux();
    }
    I2cBus::unlock();

    chOk_[muxCh] = ok;
    return ok;
}

bool AnalogOutputs::writeMilliamps(uint8_t ch, float mA, uint16_t* outCounts) {
    if (ch >= 4) return false;
    if (mA < 4.0f) mA = 4.0f;
    if (mA > 20.0f) mA = 20.0f;
    const float norm = (mA - 4.0f) / 16.0f; // 0.0 .. 1.0 -> 0V .. 5V
    const uint16_t counts = static_cast<uint16_t>(lroundf(norm * 4095.0f));
    if (outCounts) *outCounts = counts;
    return writeMcp4725(ch, counts);
}

bool AnalogOutputs::update(const NocConfig& cfg, ProcessData& proc) {
    bool anyFail = false;

    for (uint8_t ch = 0; ch < 4; ++ch) {
        const AnalogChannelConfig& cc = cfg.analogCh[ch];
        const float val = selectVariableValue(cc.variable, proc);
        const float span = (cc.maxVal - cc.minVal);

        float norm = 0.0f;
        if (fabsf(span) > 1e-4f) {
            norm = (val - cc.minVal) / span;
        }
        if (norm < 0.0f) norm = 0.0f;
        if (norm > 1.0f) norm = 1.0f;

        // Apply per-channel calibration trim & gain
        float scaledCounts = (norm * 4095.0f) * cc.spanGain + static_cast<float>(cc.zeroTrim);
        if (scaledCounts < 0.0f) scaledCounts = 0.0f;
        if (scaledCounts > 4095.0f) scaledCounts = 4095.0f;

        const uint16_t counts = static_cast<uint16_t>(lroundf(scaledCounts));
        proc.dacCounts[ch] = counts;
        proc.dacMilliamps[ch] = 4.0f + (static_cast<float>(counts) / 4095.0f) * 16.0f;

        if (!writeMcp4725(ch, counts)) {
            anyFail = true;
        }
    }

    allOk_ = !anyFail;
    proc.dacOk = allOk_;
    return allOk_;
}

} // namespace noc
