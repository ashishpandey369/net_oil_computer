#include "config_manager.h"
#include <Preferences.h>
#include <string.h>

namespace noc {

namespace {
constexpr const char* NVS_NAMESPACE = "noc_cfg";
constexpr const char* NVS_KEY_BLOB  = "cfg_v2";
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
    cfg.gasDensityTolKgM3   = 15.0f;

    // Alarms, Password PIN & Volumetric Pulse Output
    cfg.hiWaterCutPct      = 50.0f;
    cfg.hiWaterCutHystPct  = 2.0f;
    cfg.hiWcDelaySec       = 2;
    cfg.oilPulseVolumeM3   = 0.10f; // 1 pulse per 0.10 m3 (100 L)
    cfg.oilPulseWidthMs    = 120;
    cfg.faultRelayFailSafe = false;
    cfg.configPin          = 1234;  // Default password PIN (#24)

    // RS-485 Port 1 (Modbus Master - Coriolis Mass Flowmeter)
    cfg.inputMode          = InputSourceMode::BENCH_SIMULATOR;
    cfg.flowInputType      = FlowInputType::MASS_KGH; // #4 Coriolis Mass Flow (kg/h)
    cfg.meterSlaveId       = 1;
    cfg.masterBaud         = 9600;
    cfg.pollIntervalMs     = 500;
    cfg.commTimeoutMs      = 3000;
    cfg.regGrossFlow       = 0;   // Float pair 0..1 (Mass or Volumetric flow)
    cfg.regDensity         = 2;   // Float pair 2..3 (Mixture density kg/m3)
    cfg.regTemperature     = 4;   // Float pair 4..5 (Temperature C)
    cfg.masterUseInputRegs = true;
    cfg.floatOrder         = FloatByteOrder::ABCD;

    // RS-485 Port 2 (Modbus Slave - Telemetry / SCADA)
    cfg.slaveId            = 10;
    cfg.slaveBaud          = 19200;

    // 4 Isolated 4-20 mA Analog Outputs (#19, #20, #21, #18):
    // CH1: Gross Crude Flow Rate, CH2: Net Oil Flow Rate, CH3: Water Cut %, CH4: Mixture Density
    cfg.analogCh[0] = { AnalogOutputVar::GROSS_FLOW,    0.0f,   100.0f,  0, 1.0f };
    cfg.analogCh[1] = { AnalogOutputVar::NET_OIL_FLOW,  0.0f,   100.0f,  0, 1.0f };
    cfg.analogCh[2] = { AnalogOutputVar::WATER_CUT_PCT, 0.0f,   100.0f,  0, 1.0f };
    cfg.analogCh[3] = { AnalogOutputVar::DENSITY,       750.0f, 1050.0f, 0, 1.0f };

    // Bench Simulator Initial Values (37,612.5 kg/h @ 885 kg/m3 = 42.50 m3/h)
    cfg.simRawFlow     = 37612.5f;
    cfg.simDensityKgM3 = 885.0f;
    cfg.simTempC       = 32.0f;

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
