#pragma once

#include <stdint.h>

// =============================================================================
// Coriolis 3-Knob Flowmeter Simulator — Module-to-ESP32 Pinout (pins.h)
// Target: ESP32 DevKit (esp32dev)
// Hardware: ESP32 + 3 Potentiometers (Flow, Density, Temp) + 1 TTL-to-RS485
// =============================================================================

// --- 3 Bench Simulator Potentiometers (ADC1 channels, 0..3.3V wiper) ---
// Connect Pot Outer Pins to 3.3V and GND; connect Wiper (middle pin) to GPIO:
constexpr int8_t PIN_POT_FLOW    = 34; // Knob 1: Gross Flow (0.0 .. 120.0 m3/h)
constexpr int8_t PIN_POT_DENSITY = 35; // Knob 2: Mixture Density (780.0 .. 1050.0 kg/m3)
constexpr int8_t PIN_POT_TEMP    = 32; // Knob 3: Fluid Temperature (5.0 .. 95.0 deg C)

// --- RS-485 Interface to NOC Port 1 (Master) via UART2 ---
// Waveshare Isolated TTL-to-RS485 uses hardware auto-direction (DE/RE = -1).
// If using a MAX485 board with manual DE/RE pins, set PIN_RS485_DE = 4.
constexpr int8_t PIN_RS485_TX    = 17; // Connect to RS-485 Module RXD / DI
constexpr int8_t PIN_RS485_RX    = 16; // Connect to RS-485 Module TXD / RO
constexpr int8_t PIN_RS485_DE    = -1; // -1 = auto-direction; >=0 for manual DE/RE

// --- Onboard Status LED ---
constexpr int8_t PIN_STATUS_LED  = 2;  // Blinks on Modbus RTU requests from NOC
