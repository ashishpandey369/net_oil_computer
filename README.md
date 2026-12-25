# Net Oil Computer (NOC) Controller — ESP32-S3 Firmware

Industrial **Net Oil Computer (NOC)** controller firmware targeting the **ESP32-S3 DevKitC-1 (N16R8: 16 MB Flash, 8 MB OPI PSRAM)** for the Zero-PCB Bench Prototype specification.

## Hardware Bench Prototype Overview

![NOC Zero-PCB Bench Prototype Architecture](docs/hardware_architecture.jpg)

> **Note:** In the physical Zero-PCB assembly, include the **TCA9548A 8-Ch I2C Multiplexer (`0x70`)** between the ESP32-S3 (`GPIO 8 / 18`) and the four **MCP4725 (`0x60`)** DAC modules so all four 4–20 mA channels can be addressed independently.

### 3-Knob Bench Simulator Setup (Initial 2-Ch Bench Reference)

![NOC Bench Setup with 3-Knob Flowmeter Simulator](docs/bench_simulator_setup.jpg)

## Repository Subprojects

- **Main NOC Controller Firmware** (root): ESP32-S3 DevKitC-1 (N16R8) PlatformIO firmware ([src/main.cpp](src/main.cpp), [include/pins.h](include/pins.h)).
- **`simulatro/`**: Standalone ESP32 (`esp32dev`) 3-knob Coriolis Flowmeter Modbus RTU Slave simulator ([simulatro/README.md](simulatro/README.md)).
- **`web_page/`**: Browser-based Web Serial SCADA Dashboard & CSV logger connecting via Waveshare USB-to-RS485 ([web_page/README.md](web_page/README.md)).

## Hardware Architecture Implemented

1. **Main Controller**: ESP32-S3 DevKitC-1 (N16R8) dual-core FreeRTOS firmware:
   - **Core 0 (`NOC_Comm`)**: RS-485 Port 1 Modbus RTU Master polling + RS-485 Port 2 Modbus RTU Slave shadow register responder + USB Serial bench CLI.
   - **Core 1 (`NOC_Process` & `NOC_UI`)**: 10 Hz temperature-compensated Water Cut (%) and Net Oil math, 1 Hz FRAM persistence, 4-channel 4–20 mA DAC output updates, relay alarms & oil pulse output, and flicker-free PSRAM-buffered 480x320 HMI.
2. **Display & Touchscreen**: 3.5" ILI9488 SPI TFT (480x320) + XPT2046 resistive touch via `LovyanGFX`.
3. **RS-485 Port 1 (Master)**: Waveshare Isolated TTL-to-RS485 on UART1 polling Coriolis flowmeter (Gross Flow, Density, Temperature) with configurable IEEE-754 byte order (`ABCD`, `CDAB`, `BADC`, `DCBA`), plus built-in 3-parameter Bench Simulator mode.
4. **RS-485 Port 2 (Slave)**: Second isolated Waveshare TTL-to-RS485 on UART2 exposing a read-only shadow register bank (FC03 / FC04) for SCADA, DCS, or PC USB-to-RS485 telemetry.
5. **4 Isolated 4–20 mA Analog Outputs**: TCA9548A 8-Ch I2C Multiplexer (`0x70`) routing commands to 4x MCP4725 12-bit DACs (`0x60` on mux channels `0..3`), driving 0–5V to 4–20 mA loop transmitters:
   - **CH1**: Gross Crude Flow Rate (`m³/h`)
   - **CH2**: Net Oil Flow Rate (`m³/h`)
   - **CH3**: Water Cut (`%`)
   - **CH4**: Mixture Density (`kg/m³`)
6. **Non-Volatile Memory**: MB85RC64TA / MB85RC256V I2C FRAM (`0x50`) with dual-bank A/B atomic CRC32 writes every 1 second for cumulative Net Oil Total, Total Water, Gross Crude Total, Batch/Shift totals, Oil Pulse counts, and FRAM Config Backup/Restore (`0x0400`).
7. **Real-Time Clock**: DS3231 + CR2032 (`0x68`) providing timestamps and data-age diagnostics.
8. **4-Ch 5V Optocoupler Relay Outputs**:
   - **Ch 1**: Flowmeter Comm-Loss / System Fault Alarm
   - **Ch 2**: High Water Cut (HI-WC) Alarm with hysteresis and delay
   - **Ch 3**: Volumetric Oil Pulse Output
   - **Ch 4**: Spare / Auxiliary
9. **Local Keypad & Status LEDs**: 6 tactile buttons (`MENU`, `UP`, `DOWN`, `LEFT`, `RIGHT`, `ENTER`), discrete Comm/Alarm LEDs, and onboard WS2812 RGB status indicator.

---

## ESP32-S3 DevKitC-1 (N16R8) Pinout (`include/pins.h`)

| Subsystem | Signal | GPIO | Notes |
|---|---|---|---|
| **SPI TFT & Touch** | `MOSI` | `11` | Shared SPI2 / FSPI |
| | `SCLK` | `12` | Shared SPI2 / FSPI |
| | `MISO` | `13` | Shared SPI2 / FSPI |
| | `TFT_CS` | `10` | ILI9488 Chip Select |
| | `TFT_DC` | `9` | Data / Command |
| | `TFT_RST` | `14` | Display Reset |
| | `TFT_BL` | `21` | PWM Backlight |
| | `TOUCH_CS` | `15` | XPT2046 Chip Select |
| **Shared I2C Bus** | `SDA` | `8` | 400 kHz (`TCA9548A 0x70`, `FRAM 0x50`, `DS3231 0x68`) |
| | `SCL` | `18` | 4.7k pull-ups recommended |
| **RS-485 Port 1 (Master)** | `TX1` | `17` | To Waveshare Isolated TTL-RS485 (Coriolis Meter) |
| | `RX1` | `16` | Hardware auto-direction module |
| **RS-485 Port 2 (Slave)** | `TX2` | `4` | To Waveshare Isolated TTL-RS485 (SCADA / PC Bridge) |
| | `RX2` | `5` | Hardware auto-direction module |
| **4-Ch Relay Module** | `RELAY_1` | `39` | Comm-Loss / Fault Alarm |
| | `RELAY_2` | `40` | High Water Cut (HI-WC) Alarm |
| | `RELAY_3` | `41` | Volumetric Oil Pulse Output |
| | `RELAY_4` | `42` | Spare |
| **Front-Panel Keypad** | `MENU` | `1` | Active-LOW (`INPUT_PULLUP`) |
| | `UP` | `2` | Active-LOW |
| | `DOWN` | `6` | Active-LOW |
| | `LEFT` | `7` | Active-LOW |
| | `RIGHT` | `38` | Active-LOW |
| | `ENTER` | `47` | Active-LOW |
| **Status LEDs** | `COMM_OK` | `43` | Front-panel green LED + resistor |
| | `ALARM` | `44` | Front-panel red LED + resistor |
| | `RGB` | `48` | Onboard DevKitC-1 WS2812 |

---

## RS-485 Port 2 Modbus Slave Shadow Register Map (`include/modbus_map.h`)

Supports **Function Code 03 (Read Holding Registers)** and **Function Code 04 (Read Input Registers)**. Default Slave ID: `10`, Baud: `19200 8N1`. IEEE-754 floats use standard big-endian (`ABCD`) across 2 registers:

| Registers | Type | Description |
|---|---|---|
| `0..1` | `float32` | Gross Crude Flow Rate (`m³/h`) |
| `2..3` | `float32` | Net Oil Flow Rate (`m³/h`) |
| `4..5` | `float32` | Water Flow Rate (`m³/h`) |
| `6..7` | `float32` | Water Cut (`%`) |
| `8..9` | `float32` | Mixture Density (`kg/m³`, Coriolis measured) |
| `10..11` | `float32` | Fluid Temperature (`°C`) |
| `12..13` | `float32` | Temp-Compensated Dry Oil Density (`kg/m³`) |
| `14..15` | `float32` | Temp-Compensated Water Density (`kg/m³`) |
| `16..17` | `float32` | Volume Correction Factor (VCF) |
| `18..19` | `float32` | Gross Crude Total (`m³`) |
| `20..21` | `float32` | Net Oil Total (`m³`) |
| `22..23` | `float32` | Total Water (`m³`) |
| `24..25` | `float32` | Batch / Shift Net Oil (`m³`) |
| `26..27` | `float32` | Batch / Shift Water (`m³`) |
| `28..35` | `float32` | Analog Outputs CH1..CH4 (`4.00–20.00 mA`: Gross, Net Oil, Water Cut, Density) |
| `36` | `uint16` | Fault Bitmask (`Bit0`=Comm, `Bit1`=HI-WC, `Bit8`=Entrained Gas, `Bit9`=Unreliable Calc) |
| `37` | `uint16` | Relay States Bitmask (Bits `0..3`) |
| `38` | `uint16` | Input Mode (`0`=Coriolis Modbus, `1`=Bench Simulator) |
| `39` | `uint16` | Meter Online (`1`=Online, `0`=Comm-Loss) |
| `40` | `uint16` | Data Age (`seconds`) |
| `41` | `uint16` | Hardware Health (`Bit0`=FRAM, `Bit1`=RTC, `Bit2`=DAC, `Bit3`=CfgBackup) |
| `42..43` | `uint32` | RTC Unix Timestamp |
| `44..45` | `uint32` | Volumetric Oil Pulse Count |
| `50..51` | `float32` | Dry Oil Reference Density @15°C (`kg/m³`) |
| `52..53` | `float32` | Water Reference Density @15°C (`kg/m³`) |
| `54..55` | `float32` | Mixture Mass Flow Rate (`kg/h`) |
| `56` | `uint16` | Flow Input Type (`0`=Vol m³/h, `1`=Mass kg/h, `2`=Mass t/h) |
| `57` | `uint16` | FRAM Config Backup Valid (`1`=Valid, `0`=None) |

## Build & Upload

```powershell
pio run
pio run --target upload
pio device monitor -b 115200
```
