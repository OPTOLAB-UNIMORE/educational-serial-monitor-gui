# Serial Protocol Example

This file is intentionally simple and can be extended during lessons.

## Example Commands Sent By The GUI

```text
START
STOP
SET_PERIOD 500
SET_RESOLUTION 10
SET_PIN 0
ADS_TEST_READ
ADS_TEST_WRITE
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

For the Arduino Uno R3 + ADS1256 firmware, enable `ADS1256 connected` in the GUI. The pin selector becomes `ADS1` to `ADS8`, mapped to ADS1256 `AIN0` to `AIN7`, and the resolution selector allows 8 to 24 bit. Example ADS1256 messages:

```text
INFO Arduino Uno R3 ADS1256 analog read
ACK ADS_TEST_READ status=0x01 mux=0x08 adcon=0x00 drate=0x23 raw24=12345
DATA t_ms=1234 raw=12345 raw24=12345 value=0.003679 unit=V res=24 pin=ADS1
STATUS running=1 period_ms=100 resolution_bits=24 pin=ADS1 drate=0x23
```

## Notes For Real Sensors

The Arduino sketch keeps the simulated sensor inside `readAnalogSensor()`. To use real hardware on Arduino Uno R3, replace that function body with:

```cpp
return scaleAdcValue(analogRead(analogPin), 10, resolutionBits);
```

The second argument is `10` because the Arduino Uno R3 ADC is physically 10-bit.

For Seeed Studio XIAO ESP32S3, use `firmware/xiao_esp32s3_a3_analog_read/xiao_esp32s3_a3_analog_read.ino`. The default input is `A3`, the default resolution is 12 bit, supported resolutions are 9 to 14 bit, and the voltage conversion assumes a 3.3 V input range.

## Arduino Reset Note

Arduino Uno R3 usually resets when the serial port is opened. The GUI waits briefly after connection before enabling commands, so the first command is not sent while the board is still restarting.
