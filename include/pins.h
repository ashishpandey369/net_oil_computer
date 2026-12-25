#pragma once

#include <stdint.h>

// =============================================================================
// Net Oil Computer (NOC) — Complete Module-to-ESP32-S3 Pinout (pins.h)
// Target Board: ESP32-S3 DevKitC-1 (N16R8: 16 MB Quad Flash + 8 MB Octal PSRAM)
//
// Reserved / Do-Not-Use GPIOs on N16R8:
//   - GPIO 0      : Boot strapping pin
//   - GPIO 19, 20 : Native USB-OTG CDC (D- / D+)
//   - GPIO 26..32 : Internal SPI Flash
//   - GPIO 33..37 : Internal Octal PSRAM (N16R8)
//   - GPIO 45, 46 : Strapping pins (VDD_SPI / LOG)
// =============================================================================

// -----------------------------------------------------------------------------
// 1. 3.5" ILI9488 SPI TFT LCD + XPT2046 Resistive Touch (14-Pin JST-XH Harness)
//    Module Pins -> ESP32-S3 GPIOs (Shared SPI2 / FSPI Bus)
//      VCC  -> 3.3V / 5V (per module regulator)    GND -> GND
//      LED  -> GPIO 21 (PWM Backlight)
//      MOSI / SDI  -> GPIO 11   |   T_DIN -> GPIO 11 (shared)
//      SCK  / SCLK -> GPIO 12   |   T_CLK -> GPIO 12 (shared)
//      MISO / SDO  -> GPIO 13   |   T_DO  -> GPIO 13 (shared)
//      CS   (TFT)  -> GPIO 10   |   T_CS  -> GPIO 15
//      DC   (RS)   -> GPIO 9    |   T_IRQ -> Not Connected (-1, polled via SPI)
//      RESET       -> GPIO 14
// -----------------------------------------------------------------------------
constexpr int8_t PIN_SPI_MOSI  = 11;
constexpr int8_t PIN_SPI_SCLK  = 12;
constexpr int8_t PIN_SPI_MISO  = 13;

constexpr int8_t PIN_TFT_CS    = 10;
constexpr int8_t PIN_TFT_DC    = 9;
constexpr int8_t PIN_TFT_RST   = 14;
constexpr int8_t PIN_TFT_BL    = 21;

constexpr int8_t PIN_TOUCH_CS  = 15;
constexpr int8_t PIN_TOUCH_IRQ = -1;

// -----------------------------------------------------------------------------
// 2. Shared I2C Bus:
//    - TCA9548A 8-Ch I2C Multiplexer (0x70) -> 4x MCP4725 DACs (0x60 on Ch0..Ch3)
//      * Mux Ch0 -> MCP4725 #1 -> 4-20 mA Loop #1 (Net Oil Flow)
//      * Mux Ch1 -> MCP4725 #2 -> 4-20 mA Loop #2 (Water Cut %)
//      * Mux Ch2 -> MCP4725 #3 -> 4-20 mA Loop #3 (Gross / Water Flow)
//      * Mux Ch3 -> MCP4725 #4 -> 4-20 mA Loop #4 (Density / Temperature)
//    - MB85RC64TA / MB85RC256V FRAM (0x50)
//    - DS3231 Real-Time Clock + CR2032 (0x68)
// -----------------------------------------------------------------------------
constexpr int8_t   PIN_I2C_SDA       = 8;
constexpr int8_t   PIN_I2C_SCL       = 18;
constexpr uint32_t I2C_CLOCK_HZ      = 400000;

constexpr uint8_t I2C_ADDR_TCA9548A  = 0x70;
constexpr uint8_t I2C_ADDR_MCP4725   = 0x60;
constexpr uint8_t I2C_ADDR_FRAM      = 0x50;
constexpr uint8_t I2C_ADDR_DS3231    = 0x68;

constexpr uint8_t DAC_MUX_CH_OIL     = 0;
constexpr uint8_t DAC_MUX_CH_WC      = 1;
constexpr uint8_t DAC_MUX_CH_GROSS   = 2;
constexpr uint8_t DAC_MUX_CH_DENS    = 3;

// -----------------------------------------------------------------------------
// 3. RS-485 Port 1: Modbus RTU Master (Waveshare Isolated TTL-to-RS485 -> UART1)
//    Connects to Field Coriolis Flowmeter (or 3-Knob Flowmeter Simulator) A+ / B-
//    Waveshare Isolated TTL-to-RS485 uses hardware auto-direction (DE/RE = -1)
// -----------------------------------------------------------------------------
constexpr int8_t PIN_RS485_M_TX = 17; // Connect to Module RXD/DI (per board silkscreen)
constexpr int8_t PIN_RS485_M_RX = 16; // Connect to Module TXD/RO (per board silkscreen)
constexpr int8_t PIN_RS485_M_DE = -1; // Hardware auto-direction

// -----------------------------------------------------------------------------
// 4. RS-485 Port 2: Modbus RTU Slave (Waveshare Isolated TTL-to-RS485 -> UART2)
//    Connects to PC Telemetry Bridge (Waveshare USB-to-RS485) / SCADA / DCS A+ / B-
// -----------------------------------------------------------------------------
constexpr int8_t PIN_RS485_S_TX = 4;  // Connect to Module RXD/DI
constexpr int8_t PIN_RS485_S_RX = 5;  // Connect to Module TXD/RO
constexpr int8_t PIN_RS485_S_DE = -1; // Hardware auto-direction

// -----------------------------------------------------------------------------
// 5. 4-Channel 5V Optocoupler Relay Module (Powered from 5.0V LM2596 Buck Rail)
//    Most 5V optocoupler relay modules are Active-LOW (INx = LOW energizes coil)
// -----------------------------------------------------------------------------
constexpr int8_t PIN_RELAY_1_FAULT = 39; // IN1: Flowmeter Comm-Loss / Fault Alarm
constexpr int8_t PIN_RELAY_2_HIWC  = 40; // IN2: High Water Cut (HI-WC) Alarm
constexpr int8_t PIN_RELAY_3_PULSE = 41; // IN3: Volumetric Oil Pulse Output
constexpr int8_t PIN_RELAY_4_SPARE = 42; // IN4: Spare / Auxiliary Output
constexpr bool   RELAY_ACTIVE_LOW  = true;

// -----------------------------------------------------------------------------
// 6. Front-Panel Tactile Keypad (6 Buttons, Active-LOW to GND w/ Internal Pull-Up)
// -----------------------------------------------------------------------------
constexpr int8_t PIN_BTN_MENU  = 1;
constexpr int8_t PIN_BTN_UP    = 2;
constexpr int8_t PIN_BTN_DOWN  = 6;
constexpr int8_t PIN_BTN_LEFT  = 7;
constexpr int8_t PIN_BTN_RIGHT = 38;
constexpr int8_t PIN_BTN_ENTER = 47;

// -----------------------------------------------------------------------------
// 7. Front-Panel Status LEDs & DevKitC-1 Onboard WS2812 RGB LED
//    Note: USB CDC Serial uses GPIO 19/20, so GPIO 43/44 are free digital outputs
// -----------------------------------------------------------------------------
constexpr int8_t PIN_LED_COMM_OK = 43; // External Green Comm-OK LED (+ 330R/1k resistor)
constexpr int8_t PIN_LED_ALARM   = 44; // External Red Fault/Alarm LED (+ 330R/1k resistor)
constexpr int8_t PIN_LED_RGB     = 48; // DevKitC-1 Onboard WS2812 RGB Status LED
