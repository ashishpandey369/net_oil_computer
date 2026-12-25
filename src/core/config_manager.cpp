#include "config_manager.h"
#include <Preferences.h>
#include <string.h>

namespace noc {

namespace {
constexpr const char* NVS_NAMESPACE = "noc_cfg";
constexpr const char* NVS_KEY_BLOB  = "cfg_v1";
} // namespace

void ConfigManager::loadDefaults(NocConfig& cfg) {
    memset(&cfg, 0, sizeof(cfg));
    cfg.magic   = CONFIG_MAGIC;
    cfg.version = CONFIG_VERSION;

    // Fluid & Temperature Compensation (Standard Crude / Water defaults)
    cfg.refTempC            = 15.0f;
    cfg.oilDensityRefKgM3   = 850.0f;
    cfg.waterDensityRefKgM3 = 1000.0f;
    cfg.oilThermalExpPerC   = 0.00080f;
    cfg.waterThermalExpPerC = 0.00021f;
    cfg.applyVcfShrinkage   = true;
    cfg.lowFlowCutoffM3h    = 0.05f;

    // Alarms & Volumetric Pulse Output
    cfg.hiWaterCutPct      = 50.0f;
    cfg.hiWaterCutHystPct  = 2.0f;
    cfg.hiWcDelaySec       = 2;
    cfg.oilPulseVolumeM3   = 0.10f; // 1 pulse per 0.10 m3 (100 L)
    cfg.oilPulseWidthMs    = 120;
    cfg.faultRelayFailSafe = false;

    // RS-485 Port 1 (Modbus Master - Coriolis Flowmeter)
    cfg.inputMode          = InputSourceMode::BENCH_SIMULATOR; // Safe out-of-box bench default
    cfg.meterSlaveId       = 1;
    cfg.masterBaud         = 9600;
    cfg.pollIntervalMs     = 500;
    cfg.commTimeoutMs      = 3000;
    cfg.regGrossFlow       = 0;   // Float pair 0..1
    cfg.regDensity         = 2;   // Float pair 2..3
    cfg.regTemperature     = 4;   // Float pair 4..5
    cfg.masterUseInputRegs = true;
    cfg.floatOrder         = FloatByteOrder::ABCD;

    // RS-485 Port 2 (Modbus Slave - SCADA/PC Bridge)
    cfg.slaveId            = 10;
    cfg.slaveBaud          = 19200;

    // 4 Isolated 4-20 mA Analog Outputs (per Technical Compliance Sheet)
    // Ch1: Net Oil Flow, Ch2: Water Cut %, Ch3: Gross Flow, Ch4: Density
    cfg.analogCh[0] = { AnalogOutputVar::NET_OIL_FLOW,  0.0f,   100.0f,  0, 1.0f };
    cfg.analogCh[1] = { AnalogOutputVar::WATER_CUT_PCT, 0.0f,   100.0f,  0, 1.0f };
    cfg.analogCh[2] = { AnalogOutputVar::GROSS_FLOW,    0.0f,   100.0f,  0, 1.0f };
    cfg.analogCh[3] = { AnalogOutputVar::DENSITY,       750.0f, 1050.0f, 0, 1.0f };

    // Bench Simulator Initial Values (for 3-knob bench verification)
    cfg.simGrossFlowM3h = 42.50f;
    cfg.simDensityKgM3  = 885.0f;
    cfg.simTempC        = 32.0f;

    cfg.touchCalibrated = false;
}

bool ConfigManager::load(NocConfig& cfg) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        loadDefaults(cfg);
        return false;
    }

    size_t len = prefs.getBytesLength(NVS_KEY_BLOB);
    if (len != sizeof(NocConfig)) {
        prefs.end();
        loadDefaults(cfg);
        save(cfg);
        return false;
    }

    NocConfig tmp{};
    size_t readBytes = prefs.getBytes(NVS_KEY_BLOB, &tmp, sizeof(NocConfig));
    prefs.end();

    if (readBytes != sizeof(NocConfig) ||
        tmp.magic != CONFIG_MAGIC ||
        tmp.version != CONFIG_VERSION) {
        loadDefaults(cfg);
        save(cfg);
        return false;
    }

    cfg = tmp;
    return true;
}

bool ConfigManager::save(const NocConfig& cfg) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return false;
    }
    size_t written = prefs.putBytes(NVS_KEY_BLOB, &cfg, sizeof(NocConfig));
    prefs.end();
    return written == sizeof(NocConfig);
}

void ConfigManager::factoryReset(NocConfig& cfg) {
    loadDefaults(cfg);
    save(cfg);
}

} // namespace noc
