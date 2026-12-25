#pragma once

#include <stdint.h>

namespace noc {

// =============================================================================
// RS-485 Port 2 Modbus RTU Slave Shadow Register Map (Read-Only FC03 & FC04)
// IEEE-754 floats are encoded in 2 consecutive 16-bit registers (ABCD big-endian).
// =============================================================================
namespace ModbusSlaveMap {
    // --- Floating-Point Process Telemetry (2 registers per float) ---
    constexpr uint16_t REG_GROSS_FLOW_M3H    = 0;   // 0..1   Gross Crude Flow Rate (m3/h)
    constexpr uint16_t REG_NET_OIL_FLOW_M3H  = 2;   // 2..3   Net Oil Flow Rate (m3/h)
    constexpr uint16_t REG_WATER_FLOW_M3H    = 4;   // 4..5   Water Flow Rate (m3/h)
    constexpr uint16_t REG_WATER_CUT_PCT     = 6;   // 6..7   Water Cut (%)
    constexpr uint16_t REG_DENSITY_KGM3      = 8;   // 8..9   Mixture Density (kg/m3)
    constexpr uint16_t REG_TEMPERATURE_C     = 10;  // 10..11 Temperature (C)
    constexpr uint16_t REG_COMP_OIL_DENS     = 12;  // 12..13 Comp Dry Oil Density @T (kg/m3)
    constexpr uint16_t REG_COMP_WATER_DENS   = 14;  // 14..15 Comp Water Density @T (kg/m3)
    constexpr uint16_t REG_VCF               = 16;  // 16..17 Volume Correction Factor

    // --- Cumulative & Batch Totalizers (float32, 2 registers each) ---
    constexpr uint16_t REG_TOT_GROSS_M3      = 18;  // 18..19 Gross Crude Total (m3)
    constexpr uint16_t REG_TOT_NET_OIL_M3    = 20;  // 20..21 Net Oil Total (m3)
    constexpr uint16_t REG_TOT_WATER_M3      = 22;  // 22..23 Total Water (m3)
    constexpr uint16_t REG_SHIFT_NET_OIL_M3  = 24;  // 24..25 Batch/Shift Net Oil (m3)
    constexpr uint16_t REG_SHIFT_WATER_M3    = 26;  // 26..27 Batch/Shift Water (m3)

    // --- 4-20 mA Output Telemetry (mA, float32) ---
    constexpr uint16_t REG_AO1_MA            = 28;  // 28..29 CH1: Gross Crude Flow Rate (mA)
    constexpr uint16_t REG_AO2_MA            = 30;  // 30..31 CH2: Net Oil Flow Rate (mA)
    constexpr uint16_t REG_AO3_MA            = 32;  // 32..33 CH3: Water Cut % (mA)
    constexpr uint16_t REG_AO4_MA            = 34;  // 34..35 CH4: Mixture Density (mA)

    // --- Status, Faults, Timestamps & Pulse Counts (16-bit / 32-bit integers) ---
    constexpr uint16_t REG_FAULT_MASK        = 36;  // Bitmask (see FaultBit in noc_types.h)
    constexpr uint16_t REG_RELAY_MASK        = 37;  // Bits 0..3 = Relay 1..4 states
    constexpr uint16_t REG_INPUT_MODE        = 38;  // 0=Coriolis Modbus, 1=Bench Simulator
    constexpr uint16_t REG_METER_ONLINE      = 39;  // 1=Online, 0=Comm-Loss
    constexpr uint16_t REG_DATA_AGE_SEC      = 40;  // Seconds since last valid flowmeter frame
    constexpr uint16_t REG_HW_HEALTH_MASK    = 41;  // Bit0=FRAM, Bit1=RTC, Bit2=DAC, Bit3=CfgBackup
    constexpr uint16_t REG_UNIX_TIME_HI      = 42;  // RTC Unix Timestamp MSW
    constexpr uint16_t REG_UNIX_TIME_LO      = 43;  // RTC Unix Timestamp LSW
    constexpr uint16_t REG_OIL_PULSE_HI      = 44;  // Volumetric Oil Pulse Counter MSW
    constexpr uint16_t REG_OIL_PULSE_LO      = 45;  // Volumetric Oil Pulse Counter LSW
    constexpr uint16_t REG_POLL_OK_HI        = 46;  // Port 1 Poll OK Count MSW
    constexpr uint16_t REG_POLL_OK_LO        = 47;  // Port 1 Poll OK Count LSW
    constexpr uint16_t REG_POLL_ERR_HI       = 48;  // Port 1 Poll Error Count MSW
    constexpr uint16_t REG_POLL_ERR_LO       = 49;  // Port 1 Poll Error Count LSW

    // --- Extended Reference & Mass Flow Telemetry (#4, #7, #8, #23) ---
    constexpr uint16_t REG_REF_OIL_DENS      = 50;  // 50..51 Dry Oil Ref Density @15C (kg/m3)
    constexpr uint16_t REG_REF_WATER_DENS    = 52;  // 52..53 Water Ref Density @15C (kg/m3)
    constexpr uint16_t REG_MASS_FLOW_KGH     = 54;  // 54..55 Mixture Mass Flow (kg/h)
    constexpr uint16_t REG_FLOW_INPUT_TYPE   = 56;  // 0=Vol m3/h, 1=Mass kg/h, 2=Mass t/h
    constexpr uint16_t REG_CFG_BACKUP_OK     = 57;  // 1=FRAM Config Backup Valid

    constexpr uint16_t TOTAL_REG_COUNT       = 58;
}

} // namespace noc
