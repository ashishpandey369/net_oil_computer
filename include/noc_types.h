#pragma once

#include <stdint.h>
#include <stdbool.h>

namespace noc {

// Operating source for live process inputs
enum class InputSourceMode : uint8_t {
    MODBUS_FLOWMETER = 0, // Poll external Coriolis flowmeter via RS-485 Port 1
    BENCH_SIMULATOR  = 1  // Internal / Serial 3-parameter simulator (Flow, Density, Temp)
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
    constexpr uint16_t NONE           = 0x0000;
    constexpr uint16_t FLOWMETER_COMM = (1U << 0); // RS-485 Port 1 timeout / CRC error
    constexpr uint16_t HIGH_WATER_CUT = (1U << 1); // Water Cut >= HI-WC threshold
    constexpr uint16_t DENSITY_RANGE  = (1U << 2); // Measured density outside valid window
    constexpr uint16_t TEMP_RANGE     = (1U << 3); // Temperature outside valid window
    constexpr uint16_t FRAM_ERROR     = (1U << 4); // Non-volatile FRAM missing or CRC fail
    constexpr uint16_t RTC_ERROR      = (1U << 5); // DS3231 missing or battery lost power
    constexpr uint16_t DAC_ERROR      = (1U << 6); // TCA9548A / MCP4725 I2C NACK
    constexpr uint16_t SIMULATOR_ACT  = (1U << 7); // Bench simulator active (informational)
}

// Per-channel 4-20 mA configuration (DAC 0-5V -> 4-20mA Loop Module)
struct AnalogChannelConfig {
    AnalogOutputVar variable;
    float minVal;      // Engineering value corresponding to 4.00 mA (0 V DAC)
    float maxVal;      // Engineering value corresponding to 20.00 mA (5 V DAC)
    int16_t zeroTrim;  // Fine offset in DAC counts (-200..+200)
    float spanGain;    // Fine gain multiplier (0.90..1.10)
};

// Persistent system configuration (stored in ESP32 NVS)
struct NocConfig {
    uint32_t magic;
    uint16_t version;

    // Fluid & Temperature Compensation Parameters
    float refTempC;           // Reference temperature (default 15.0 C)
    float oilDensityRefKgM3;  // Pure dry oil density at refTempC (default 850.0 kg/m3)
    float waterDensityRefKgM3;// Pure water/brine density at refTempC (default 1000.0 kg/m3)
    float oilThermalExpPerC;  // Oil thermal expansion coeff alpha_o (default 0.00080 /C)
    float waterThermalExpPerC;// Water thermal expansion coeff alpha_w (default 0.00021 /C)
    bool  applyVcfShrinkage;  // Apply Volume Correction Factor to Net Oil Flow
    float lowFlowCutoffM3h;   // Zero-clamp below this gross flow (default 0.05 m3/h)

    // Alarms & Pulse Output
    float hiWaterCutPct;      // HI-WC alarm trigger % (default 50.0 %)
    float hiWaterCutHystPct;  // HI-WC hysteresis % (default 2.0 %)
    uint16_t hiWcDelaySec;    // Delay before latching HI-WC relay (default 2 s)
    float oilPulseVolumeM3;   // Volumetric oil per Relay 3 pulse (default 0.10 m3 = 100 L)
    uint16_t oilPulseWidthMs; // Relay 3 pulse duration ms (default 120 ms)
    bool faultRelayFailSafe;  // Energize Relay 1 normally and drop on fault if true

    // RS-485 Port 1 (Modbus Master - Coriolis Flowmeter)
    InputSourceMode inputMode;
    uint8_t  meterSlaveId;
    uint32_t masterBaud;
    uint16_t pollIntervalMs;
    uint16_t commTimeoutMs;
    uint16_t regGrossFlow;    // Starting register (Input/Holding)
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
    float simGrossFlowM3h;
    float simDensityKgM3;
    float simTempC;

    // Touch Calibration (LovyanGFX XPT2046)
    bool touchCalibrated;
    uint16_t touchCalData[8];
};

// Live process measurements & calculations (updated @ 10 Hz)
struct ProcessData {
    // Raw sensor inputs
    float grossFlowM3h;       // Raw gross volumetric flow (m3/h)
    float densityKgM3;        // Measured fluid mixture density (kg/m3)
    float temperatureC;       // Measured fluid temperature (C)

    // Temperature-compensated & calculated outputs
    float compOilDensityKgM3; // rho_oil(T)
    float compWaterDensityKgM3; // rho_water(T)
    float waterCutPct;        // 0.0 .. 100.0 %
    float netOilFlowM3h;      // Net oil flowrate (m3/h)
    float waterFlowM3h;       // Water flowrate (m3/h)
    float vcf;                // Volume Correction Factor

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
    bool rtcOk;
    bool dacOk;
};

// Persistent non-volatile totalizers (stored every 1s in FRAM with CRC32)
struct TotalizerData {
    uint32_t magic;
    uint32_t sequence;
    double   grossTotalM3;
    double   netOilTotalM3;
    double   waterTotalM3;
    double   shiftNetOilM3;
    double   shiftWaterM3;
    uint32_t oilPulseCount;
    uint32_t lastSaveUnix;
    uint32_t crc32;
};

// Fault / Batch Event Log Entry (ring buffer in RAM + FRAM)
struct EventLogEntry {
    uint32_t unixTime;
    uint16_t faultMask;
    uint8_t  eventCode;   // 1=Boot, 2=CommLoss, 3=CommRestore, 4=HiWC, 5=ResetTot
    float    waterCutPct;
};

} // namespace noc
