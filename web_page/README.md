# NOC Web SCADA Dashboard (`web_page/`)

Browser-based full working SCADA dashboard, live **3.5" ILI9488 TFT screen mirror**, and **CSV telemetry logger** for the **Net Oil Computer (NOC)** project.

## Capabilities
- **Web Serial Modbus RTU Master**: Connects directly in Chrome/Edge to the **Waveshare Industrial USB-to-RS485** bridge wired to Port 2 Slave (`19200 8N1`, Slave ID `10`, registers `0..49`).
- **Interactive 3.5" TFT Screen Mirror (480×320)**: Renders all 4 firmware screens (`DASHBOARD`, `I/O & SIM`, `SETTINGS`, `LOGS`) with clickable screen tabs and virtual `MENU`, `UP`, `DOWN`, `LEFT`, `RIGHT`, `ENTER` keypad buttons.
- **Demo Mode (3-Knob Simulator Sliders)**: Runs live out-of-the-box without hardware attached, computing temperature-compensated Water Cut %, Net Oil Flow, VCF, totalizers, and `4–20 mA` loop outputs.
- **Trend Chart, Shadow Register Table & CSV Export**: Plots the last 60 samples and logs telemetry for one-click `.csv` export.

## How to Run
1. Open [index.html](index.html) directly in **Google Chrome** or **Microsoft Edge**, or serve locally:
   ```powershell
   cd D:\projects\noc\web_page
   python -m http.server 8080
   ```
2. Open `http://localhost:8080` in Chrome/Edge, then click **Connect USB-RS485** (or explore immediately in **Demo Mode**).
