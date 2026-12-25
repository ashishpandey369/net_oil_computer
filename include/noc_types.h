#pragma once

#include <stdint.h>
#include <stdbool.h>

namespace noc {

// Operating source for live process inputs
enum class InputSourceMode : uint8_t {
    MODBUS_FLOWMETER = 0, // Poll external Coriolis flowmeter via RS-485 Port 1
    BENCH_SIMULATOR  = 1  // Internal / Serial 3-parameter simulator (Flow, Density, Temp)
};

// Flowmeter input engineering units (#4: Coriolis outputs mass flow, density, temp)
enum class FlowInputType : uint8_t {
    VOL_M3H  = 0, // Direct volumetric gross flow (m3/h)
    MASS_KGH = 1, // Coriolis mixture mass flow (kg/h) -> Gross Vol = Mass / Density
    MASS_TH  = 2  // Coriolis mixture mass flow (t/h)  -> Gross Vol = (Mass * 1000) / Density
};

// IEEE-754 32-bit float word/byte ordering on Coriolis meters
enum class FloatByteOrder : uint8_t {
    ABCD = 0, // Big-endian (standard Modbus)
    CDAB = 1, // Word-swapped (common in Rosemount / Micro Motion / Yokogawa)
    BADC = 2, // Byte-swapped
    DCBA = 3  // Little-endian
};

// Selectable variables for each 4-20 mA analog output channel
enum class AnalogOutputVar : uint8_t {
    NET_OIL_FLOW  = 0,
    WATER_CUT_PCT = 1,
    GROSS_FLOW    = 2,
    WATER_FLOW    = 3,
    DENSITY       = 4,
    TEMPERATURE   = 5
};

// System fault bitmask (exposed via Modbus Slave, UI banner, and Relay 1)
namespace FaultBit {
    constexpr uint16_t NONE            = 0x0000;
    constexpr uint16_t FLOWMETER_COMM  = (1U << 0); // RS-485 Port 1 timeout / CRC error
    constexpr uint16_t HIGH_WATER_CUT  = (1U << 1); // Water Cut >= HI-WC threshold
    constexpr uint16_t DENSITY_RANGE   = (1U << 2); // Measured density outside valid window
    constexpr uint16_t TEMP_RANGE      = (1U << 3); // Temperature outside valid window
    constexpr uint16_t FRAM_ERROR      = (1U << 4); // Non-volatile FRAM missing or CRC fail
    constexpr uint16_t RTC_ERROR       = (1U << 5); // DS3231 missing or battery lost power
    constexpr uint16_t DAC_ERROR       = (1U << 6); // TCA9548A / MCP4725 I2C NACK
    constexpr uint16_t SIMULATOR_ACT   = (1U << 7); // Bench simulator active (informational)
    constexpr uint16_t ENTRAINED_GAS   = (1U << 8); // Free/entrained gas (density < dry oil - tol)
    constexpr uint16_t UNRELIABLE_CALC = (1U << 9); // Computation unreliable due to gas/sensor fault
}

// Per-channel 4-20 mA configuration (DAC 0-5V -> 4-20mA Loop Module)
struct AnalogChannelConfig {
    AnalogOutputVar variable;
    float minVal;      // Engineering value corresponding to 4.00 mA (0 V DAC)
    float maxVal;      // Engineering value corresponding to 20.00 mA (5 V DAC)
    int16_t zeroTrim;  // Fine offset in DAC counts (-200..+200)
    float spanGain;    // Fine gain multiplier (0.90..1.10)
};

// Persistent system configuration (stored in ESP32 NVS + FRAM backup)
struct NocConfig {
    uint32_t magic;
    uint16_t version;

    // Fluid & Temperature Compensation Parameters
    float refTempC;           // Reference temperature (default 15.0 C)
    float oilDensityRefKgM3;  // Dry oil density at refTempC (default 850.0 kg/m3)
    float waterDensityRefKgM3;// Water density at refTempC (default 1000.0 kg/m3)
    float oilThermalExpPerC;  // Oil thermal expansion coeff alpha_o (default 0.00080 /C)
    float waterThermalExpPerC;// Water thermal expansion coeff alpha_w (default 0.00021 /C)
    bool  applyVcfShrinkage;  // Apply Volume Correction Factor to Net Oil Flow Rate
    float lowFlowCutoffM3h;   // Zero-clamp below this gross crude flow (default 0.05 m3/h)
    float gasDensityTolKgM3;  // Entrained gas trip margin below comp dry oil density (default 15.0 kg/m3)

    // Alarms, Security PIN & Pulse Output
    float hiWaterCutPct;      // HI-WC alarm trigger % (default 50.0 %)
    float hiWaterCutHystPct;  // HI-WC hysteresis % (default 2.0 %)
    uint16_t hiWcDelaySec;    // Delay before latching HI-WC relay (default 2 s)
    float oilPulseVolumeM3;   // Volumetric oil per Relay 3 pulse (default 0.10 m3 = 100 L)
    uint16_t oilPulseWidthMs; // Relay 3 pulse duration ms (default 120 ms)
    bool faultRelayFailSafe;  // Energize Relay 1 normally and drop on fault if true
    uint16_t configPin;       // 4-digit PIN protecting Settings & Totalizer Resets (default 1234)

    // RS-485 Port 1 (Modbus Master - Coriolis Mass Flowmeter)
    InputSourceMode inputMode;
    FlowInputType   flowInputType; // Mass (kg/h or t/h) vs Volumetric (m3/h)
    uint8_t  meterSlaveId;
    uint32_t masterBaud;
    uint16_t pollIntervalMs;
    uint16_t commTimeoutMs;
    uint16_t regGrossFlow;    // Starting register (Mass or Volumetric flow)
    uint16_t regDensity;
    uint16_t regTemperature;
    bool     masterUseInputRegs; // true = FC04, false = FC03
    FloatByteOrder floatOrder;

    // RS-485 Port 2 (Modbus Slave - Telemetry / SCADA)
    uint8_t  slaveId;
    uint32_t slaveBaud;

    // 4-Channel Analog Outputs (Ch0..Ch3)
    AnalogChannelConfig analogCh[4];

    // Bench Simulator Defaults
    float simRawFlow;         // Mass kg/h (when MASS_KGH) or Vol m3/h (when VOL_M3H)
    float simDensityKgM3;
    float simTempC;

    // Touch Calibration (LovyanGFX XPT2046)
    bool touchCalibrated;
    uint16_t touchCalData[8];
};

// Live process measurements & calculations (updated @ 10 Hz)
struct ProcessData {
    // Raw sensor inputs
    float rawMeterFlow;       // Raw meter flow in configured FlowInputType units
    float massFlowKgH;        // Mixture mass flow rate (kg/h)
    float grossFlowM3h;       // Gross Crude Flow Rate (m3/h, oil + water mixture)
    float densityKgM3;        // Measured Mixture Density from Coriolis meter (kg/m3)
    float temperatureC;       // Measured Fluid Temperature (C)

    // Temperature-compensated & calculated outputs
    float compOilDensityKgM3;   // Dry Oil Density @ T (kg/m3)
    float compWaterDensityKgM3; // Water Density @ T (kg/m3)
    float waterCutPct;          // Water Cut (0.0 .. 100.0 %)
    float netOilFlowM3h;        // Net Oil Flow Rate (m3/h)
    float waterFlowM3h;         // Water Flow Rate (m3/h)
    float vcf;                  // Volume Correction Factor

    // Analog output live telemetry
    float dacMilliamps[4];    // Calculated output mA (4.0 .. 20.0)
    uint16_t dacCounts[4];    // Raw 12-bit MCP4725 counts (0 .. 4095)

    // Relay states (logical ON/OFF)
    bool relayState[4];

    // Communication & Fault Diagnostics
    uint16_t faultMask;
    bool flowmeterOnline;
    uint32_t lastMeterRxMs;
    uint32_t dataAgeSec;
    uint32_t masterPollOkCount;
    uint32_t masterPollErrCount;

    // RTC & Health
    uint32_t unixTime;
    float rtcTempC;
    bool framOk;
    bool framCfgBackupOk;
    bool rtcOk;
    bool dacOk;
};

// Persistent non-volatile totalizers (stored every 1s in FRAM with CRC32)
struct TotalizerData {
    uint32_t magic;
    uint32_t sequence;
    double   grossTotalM3;    // Gross Crude Total (cumulative oil + water mixture)
    double   netOilTotalM3;   // Net Oil Total
    double   waterTotalM3;    // Total Water
    double   shiftNetOilM3;   // Batch / Shift Net Oil
    double   shiftWaterM3;    // Batch / Shift Water
    uint32_t oilPulseCount;
    uint32_t lastSaveUnix;
    uint32_t crc32;
};

// Fault / Batch Event Log Entry (ring buffer in RAM)
struct EventLogEntry {
    uint32_t unixTime;
    uint16_t faultMask;
    uint8_t  eventCode;   // 1=Boot, 2=CommLoss, 3=CommRestore, 4=HiWC, 5=ResetTot, 6=Gas/Unrel, 7=CfgBackup
    float    waterCutPct;
};

} // namespace noc
