# Coriolis 3-Knob Flowmeter Bench Simulator (ESP32)

Standalone **Modbus RTU Slave** simulator using an **ESP32 DevKit (`esp32dev`)**, **3 potentiometers** (Mixture Mass Flow, Mixture Density, Temperature), and **1 TTL-to-RS485 converter**, wired directly to **Port 1 (Master)** of the Net Oil Computer (NOC).

## Wiring (`include/pins.h`)

| Signal | ESP32 GPIO | Connection |
|---|---|---|
| **Knob 1 (Mass Flow)** | `GPIO 34` | Potentiometer 1 wiper (`3.3V` & `GND` on outer pins) |
| **Knob 2 (Mixture Density)** | `GPIO 35` | Potentiometer 2 wiper (`3.3V` & `GND` on outer pins) |
| **Knob 3 (Temperature)** | `GPIO 32` | Potentiometer 3 wiper (`3.3V` & `GND` on outer pins) |
| **RS-485 TX** | `GPIO 17` | TTL-to-RS485 module `RXD / DI` |
| **RS-485 RX** | `GPIO 16` | TTL-to-RS485 module `TXD / RO` |
| **RS-485 A+ / B-** | Terminal | Twisted-pair to NOC **Port 1 (Master)** `A+ / B-` |
| **Status LED** | `GPIO 2` | Flashes on every Modbus poll from NOC |

## Modbus RTU Slave Profile (Matches NOC Default)
- **Slave ID**: `1`
- **Serial**: `9600 8N1`
- **Function Codes**: `04` (Input Registers) & `03` (Holding Registers)
- **Register Map** (`float32` IEEE-754 big-endian `ABCD`, 2 registers each):
  - `0..1`: Mixture Mass Flow (`0 – 120,000 kg/h`, or `0 – 120 m³/h` via `unit vol`)
  - `2..3`: Mixture Density (`750.0 – 1050.0 kg/m³`; `< 835 kg/m³` tests the Entrained Gas alarm)
  - `4..5`: Fluid Temperature (`5.0 – 95.0 °C`)

## Build & Upload
```powershell
pio run
pio run --target upload
pio device monitor -b 115200
```

Serial CLI commands: `status`, `unit mass | vol`, `set <flow> <dens> <temp>`, `knobs`, `help`.
