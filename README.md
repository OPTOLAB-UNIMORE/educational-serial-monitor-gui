# Educational Serial GUI

Educational Serial GUI is a PySide6 desktop application used as a teaching example for serial device control. It shows how to build a classic GUI that can connect to a microcontroller, send text commands, receive structured serial data, plot numeric samples in real time, inspect recent data, and export samples.

The project is intentionally small and explicit. It is suitable for lessons about Qt widgets, asynchronous serial communication, Arduino-style firmware protocols, and simple analog signal visualization.

Author: GIBERTONI Giovanni  
Dipartimento di Scienze Biomediche, Metaboliche e Neuroscienze  
Universita degli Studi di Modena e Reggio Emilia (Unimore)  
giovanni.gibertoni@unimore.it

## Project Structure

- `main.py`: convenience launcher for running the application from the project root.
- `src/serial_gui/`: Python application package.
- `src/serial_gui/app.py`: Qt application bootstrap.
- `src/serial_gui/main_window.py`: main GUI class, serial communication, live plot, peak analysis, data table, and export.
- `src/serial_gui/metadata.py`: application name, version, and author metadata.
- `bin/run_gui.py`: launcher used by build and distribution scripts.
- `scripts/build_windows.ps1`: example Windows build script based on PyInstaller.
- `firmware/arduino_uno_r3_sensor_simulator/`: Arduino Uno R3 simulated analog sensor firmware.
- `firmware/arduino_real_analog_read/`: Arduino Uno R3 real analog read firmware.
- `firmware/arduino_command_demo/`: minimal serial command demo firmware.
- `firmware/xiao_esp32s3_a3_analog_read/`: Seeed Studio XIAO ESP32S3 firmware that reads analog pin `A3`.
- `firmware/arduino_uno_r3_ads1256/`: Arduino Uno R3 firmware for an external ADS1256 ADC.
- `docs/serial_protocol_example.md`: short description of the serial text protocol.

Generated folders such as `.venv/`, `__pycache__/`, `build/`, and `dist/` are not part of the teaching source code.

## Install And Run

On Windows, PySide6 may fail to install when the virtual environment is inside a deeply nested folder because some package paths become too long. A short virtual environment path is recommended:

```powershell
python -m venv C:\venvs\gui_seriale
C:\venvs\gui_seriale\Scripts\python.exe -m pip install --upgrade pip
C:\venvs\gui_seriale\Scripts\python.exe -m pip install -r requirements.txt
$env:PYTHONPATH="src"
C:\venvs\gui_seriale\Scripts\python.exe main.py
```

If your local `.venv` already works, you can also run:

```powershell
$env:PYTHONPATH="src"
.\.venv\Scripts\python.exe main.py
```

## Basic Workflow

1. Open one firmware sketch from `firmware/` with Arduino IDE.
2. Select the correct board and serial port in Arduino IDE.
3. Upload the sketch to the microcontroller.
4. Start the Python GUI.
5. Select the COM port and baud rate in the `Terminal` tab.
6. Press `Connect` and wait until the status shows that the device is ready.
7. Use `Start`, `Stop`, `Status`, `Apply sampling`, `Apply resolution`, and `Apply pin` to control the device.
8. Open `Live plot` to view the numeric signal, set the Y scale, remove DC, invert the signal, and detect peaks.
9. Open `Data array` to inspect the most recent samples.
10. Use `Export TXT` to save the samples currently kept in memory.

## Serial Protocol

The GUI sends plain text commands terminated by the selected line ending. The firmware examples understand:

```text
START
STOP
SET_PERIOD 500
SET_RESOLUTION 12
SET_PIN 3
ADS_TEST_READ
ADS_TEST_WRITE
STATUS
```

The GUI expects text lines from the serial device. Lines starting with `DATA` are treated as numeric samples. If the line contains a `value=` field, that field is used for the live plot and data table.

Example device messages:

```text
INFO Seeed Studio XIAO ESP32S3 analog read on A3
ACK START
DATA t_ms=1234 raw=2048 value=1.650 unit=V res=12 pin=A3
STATUS running=1 period_ms=10 resolution_bits=12 pin=A3
```

The optional `t_ms=` field is used by the GUI to estimate peak frequency and event rate more accurately. If `t_ms=` is missing, the GUI falls back to the sampling period selected in the interface.

## Firmware Examples

Open one of these sketches with Arduino IDE:

```text
firmware/arduino_uno_r3_sensor_simulator/arduino_uno_r3_sensor_simulator.ino
firmware/arduino_real_analog_read/arduino_real_analog_read.ino
firmware/arduino_command_demo/arduino_command_demo.ino
firmware/xiao_esp32s3_a3_analog_read/xiao_esp32s3_a3_analog_read.ino
firmware/arduino_uno_r3_ads1256/arduino_uno_r3_ads1256.ino
```

Arduino Uno R3 notes:

- The Uno ADC is physically 10 bit.
- The simulator exposes a configurable resolution field for teaching protocol design.
- Opening the serial port usually resets the board, so the GUI waits briefly before enabling commands.

Seeed Studio XIAO ESP32S3 notes:

- The default analog input is `A3`, mapped to `GPIO4` on the XIAO ESP32S3.
- Analog inputs are 3.3 V only. Do not apply 5 V to `A3`.
- The sketch accepts ADC resolutions from 9 to 14 bit.
- A sampling period of `10 ms` gives a nominal sampling rate of 100 Hz, which is suitable for many low-frequency analog signal demonstrations.

Arduino Uno R3 + ADS1256 notes:

- In the Terminal tab, enable `ADS1256 connected` to select inputs `ADS1` to `ADS8` and resolutions up to 24 bit.
- GUI inputs `ADS1` to `ADS8` map to ADS1256 inputs `AIN0` to `AIN7`, with `AINCOM` as the negative input.
- The ADS1256 always converts at 24 bit. Lower GUI resolutions are reported by scaling the 24-bit raw conversion in firmware; the plotted `value=` field remains the voltage calculated from the 24-bit conversion.
- At `PGA=1`, the ADS1256 full-scale differential range is `+/- 2 * VREF`. With the default `VREF=2.5 V`, a single-ended input against `AINCOM=GND` maps 0 to 5 V to the positive half of the bipolar ADC range.
- The default wiring is `CS=D10`, `DRDY=D9`, `RST=D8`, `DIN=D11`, `DOUT=D12`, and `SCLK=D13`.
- `Test read` sends `ADS_TEST_READ`, which reads ADS1256 registers and one sample. `Test write` sends `ADS_TEST_WRITE`, which writes the current data-rate register value and reads it back.

## Live Plot And Peak Detection

The `Live plot` tab is designed for real-time teaching demonstrations:

- `Displayed points`: number of recent samples shown in the chart.
- `Auto Y`: automatic Y-axis scaling.
- `Y min`, `Y max`, `Y step`: manual voltage scale, including sub-volt divisions such as `0.1 V/div`.
- `Remove DC`: subtracts the mean of the visible signal before plotting.
- `Invert`: inverts the plotted signal without changing the stored raw values.
- `Peaks`: enables peak detection on the displayed signal.
- `Peak prominence`: minimum peak prominence used to reject noise.
- `Min distance`: minimum time between consecutive detected peaks.
- `Main frequency` and `Rate`: estimated from the median distance between detected peaks.

The peak detector is generic. It can be used with different analog signals, for example ECG, pressure, displacement, or any signal where meaningful peaks are present. The GUI keeps only the most recent samples in memory for responsiveness during high-rate streams. The table also shows only recent values, while the plot and peak analysis operate on the recent sample buffer.

## Build A Windows Executable

```powershell
.\scripts\build_windows.ps1
```

PyInstaller output is written to `build/` and `dist/`.
