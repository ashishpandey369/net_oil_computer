#include "relay_outputs.h"
#include "pins.h"
#include <Arduino.h>

namespace noc {

namespace {
constexpr int8_t RELAY_PINS[4] = {
    PIN_RELAY_1_FAULT,
    PIN_RELAY_2_HIWC,
    PIN_RELAY_3_PULSE,
    PIN_RELAY_4_SPARE
};
} // namespace

void RelayOutputs::init() {
    for (uint8_t i = 0; i < 4; ++i) {
        pinMode(RELAY_PINS[i], OUTPUT);
        writeChannel(i, false);
    }
    hiWcLatched_ = false;
    hiWcTripStartMs_ = 0;
    pulseActive_ = false;
    queuedPulses_ = 0;
    spareState_ = false;
}

void RelayOutputs::writeChannel(uint8_t idx, bool energized) {
    if (idx >= 4) return;
    const uint8_t level = RELAY_ACTIVE_LOW ? (energized ? LOW : HIGH)
                                           : (energized ? HIGH : LOW);
    digitalWrite(RELAY_PINS[idx], level);
}

void RelayOutputs::toggleSpare() {
    spareState_ = !spareState_;
}

void RelayOutputs::setSpare(bool on) {
    spareState_ = on;
}

void RelayOutputs::update(const NocConfig& cfg,
                          ProcessData& proc,
                          TotalizerData& tot,
                          double& pulseVolumeAccumM3,
                          uint32_t nowMs) {
    // --- Channel 1: Comm-Loss / Gas / Unreliable Calc / Critical Fault Alarm ---
    const bool criticalFault = (proc.faultMask & (FaultBit::FLOWMETER_COMM |
                                                  FaultBit::FRAM_ERROR |
                                                  FaultBit::DAC_ERROR |
                                                  FaultBit::ENTRAINED_GAS |
                                                  FaultBit::UNRELIABLE_CALC)) != 0;
    const bool ch1Energized = cfg.faultRelayFailSafe ? !criticalFault : criticalFault;
    writeChannel(0, ch1Energized);
    proc.relayState[0] = criticalFault;

    // --- Channel 2: High Water Cut (HI-WC) Alarm w/ Hysteresis & Delay ---
    if (!hiWcLatched_) {
        if (proc.waterCutPct >= cfg.hiWaterCutPct) {
            if (hiWcTripStartMs_ == 0) {
                hiWcTripStartMs_ = nowMs;
            }
            if ((nowMs - hiWcTripStartMs_) >= (static_cast<uint32_t>(cfg.hiWcDelaySec) * 1000UL)) {
                hiWcLatched_ = true;
            }
        } else {
            hiWcTripStartMs_ = 0;
        }
    } else {
        const float clearThreshold = cfg.hiWaterCutPct - cfg.hiWaterCutHystPct;
        if (proc.waterCutPct <= clearThreshold) {
            hiWcLatched_ = false;
            hiWcTripStartMs_ = 0;
        }
    }

    if (hiWcLatched_) {
        proc.faultMask |= FaultBit::HIGH_WATER_CUT;
    } else {
        proc.faultMask &= ~FaultBit::HIGH_WATER_CUT;
    }
    writeChannel(1, hiWcLatched_);
    proc.relayState[1] = hiWcLatched_;

    // --- Channel 3: Volumetric Oil Pulse Output ---
    const double pulseVol = (cfg.oilPulseVolumeM3 > 0.001f)
                                ? static_cast<double>(cfg.oilPulseVolumeM3)
                                : 0.10;
    while (pulseVolumeAccumM3 >= pulseVol) {
        pulseVolumeAccumM3 -= pulseVol;
        if (queuedPulses_ < 100) {
            queuedPulses_++;
        }
        tot.oilPulseCount++;
    }

    if (pulseActive_) {
        if (static_cast<int32_t>(nowMs - pulseEndMs_) >= 0) {
            pulseActive_ = false;
            writeChannel(2, false);
            pulseCooldownEndMs_ = nowMs + cfg.oilPulseWidthMs;
        }
    } else if (queuedPulses_ > 0 &&
               static_cast<int32_t>(nowMs - pulseCooldownEndMs_) >= 0) {
        queuedPulses_--;
        pulseActive_ = true;
        pulseEndMs_ = nowMs + cfg.oilPulseWidthMs;
        writeChannel(2, true);
    }
    proc.relayState[2] = pulseActive_;

    // --- Channel 4: Spare ---
    writeChannel(3, spareState_);
    proc.relayState[3] = spareState_;
}

} // namespace noc
