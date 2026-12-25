# NOC Web SCADA Telemetry Dashboard (`web_page/`)

Browser-based SCADA dashboard and data logger for the **Net Oil Computer (NOC)** controller. Connects directly to **RS-485 Port 2 (Modbus RTU Slave)** via your **Waveshare Industrial USB-to-RS485** adapter using the browser's **Web Serial API**—no backend server required—plus an offline **Demo Mode** for bench demonstrations.

## Features
- **Live Web Serial Modbus RTU Master**: Polls registers `0..49` (`FC04`) at `19200 8N1`, Slave ID `10` (configurable).
- **Live Telemetry & Trend Chart**: Net Oil Flow, Water Cut % (with HI-WC alert indicator), Gross Flow, Water Flow, Density, Temperature, VCF, and 60-sample multi-series trend chart.
- **Analog Outputs & Relays**: Real-time `4–20 mA` bars (`AO1..AO4`), Relay `R1..R4` status, FRAM totalizers, RTC timestamp, and hardware health diagnostics.
- **CSV Export**: Logs every polled sample in-browser for one-click `.csv` export.

## How to Run
1. Open [index.html](index.html) in **Google Chrome** or **Microsoft Edge** (or serve locally with `python -m http.server 8080` from this folder).
2. Plug in the **Waveshare USB-to-RS485** bridge wired to **Port 2 (Slave)** of the NOC.
3. Click **Connect USB-RS485**, select the COM port, and live Modbus telemetry will stream into the dashboard.
4. Without hardware attached, **Demo Mode** runs automatically with interactive Flow, Density, and Temperature sliders.
