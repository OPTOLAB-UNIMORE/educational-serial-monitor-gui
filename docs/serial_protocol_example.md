# Serial Protocol Example

This file is intentionally simple and can be extended during lessons.

## Example Commands Sent By The GUI

```text
START
STOP
SET_PERIOD 500
SET_RESOLUTION 10
SET_PIN 0
STATUS
```

## Example Messages Received From The Device

```text
INFO Arduino Uno R3 sensor simulator
ACK START
DATA t_ms=1234 raw=512 value=2.502 unit=V res=10 pin=A0
STATUS running=1 period_ms=500 resolution_bits=10 pin=A0
```

Only messages starting with `DATA` are added to the data table and live plot. If the line contains `value=`, that field is used as the plotted numeric value.

## Notes For Real Sensors

The Arduino sketch keeps the simulated sensor inside `readAnalogSensor()`. To use real hardware on Arduino Uno R3, replace that function body with:

```cpp
return scaleAdcValue(analogRead(analogPin), 10, resolutionBits);
```

The second argument is `10` because the Arduino Uno R3 ADC is physically 10-bit.

For Seeed Studio XIAO ESP32S3, use `firmware/xiao_esp32s3_a3_analog_read/xiao_esp32s3_a3_analog_read.ino`. The default input is `A3`, the default resolution is 12 bit, supported resolutions are 9 to 14 bit, and the voltage conversion assumes a 3.3 V input range.

## Arduino Reset Note

Arduino Uno R3 usually resets when the serial port is opened. The GUI waits briefly after connection before enabling commands, so the first command is not sent while the board is still restarting.
