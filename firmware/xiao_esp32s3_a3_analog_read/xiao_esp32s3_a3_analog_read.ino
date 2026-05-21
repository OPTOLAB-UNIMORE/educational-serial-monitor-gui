/*
  Seeed Studio XIAO ESP32S3 analog read example.

  Purpose
  -------
  This firmware reads one analog input from a XIAO ESP32S3 and communicates
  with the Python/PySide6 serial-control GUI through a simple text protocol.

  Default hardware setup
  ----------------------
  - Analog input: A3 on the XIAO ESP32S3 header.
  - Electrical input range: 0.0 V to 3.3 V.
  - Do not apply 5 V to any XIAO ESP32S3 analog input.

  Commands accepted from the GUI
  ------------------------------
  START
    Start periodic sampling.

  STOP
    Stop periodic sampling.

  SET_PERIOD <milliseconds>
    Set the sampling period. Accepted range: 10 ms to 10000 ms.

  SET_RESOLUTION <bits>
    Set the ADC read resolution. Accepted range: 9 bit to 14 bit.

  SET_PIN <analog_pin_number>
    Select the analog input by index:
      0 -> A0
      1 -> A1
      2 -> A2
      3 -> A3
      4 -> A4
      5 -> A5

  STATUS
    Print the current firmware state.

  Example output line
  -------------------
  DATA t_ms=1234 raw=2048 value=1.650 unit=V res=12 pin=A3

  The GUI uses:
  - value=... as the plotted numeric sample.
  - t_ms=... as the sample timestamp for peak/frequency estimation.

  Arduino IDE note
  ----------------
  Select "XIAO_ESP32S3" or the matching Seeed Studio XIAO ESP32S3 board.
*/

#if !defined(ARDUINO_ARCH_ESP32)
#error "This sketch is intended for ESP32-S3 boards."
#endif

// ---------------------------------------------------------------------------
// Fixed configuration
// ---------------------------------------------------------------------------

const unsigned long SERIAL_BAUD_RATE = 115200;

// The XIAO ESP32S3 analog input range is 0 V to 3.3 V.
const float ADC_REFERENCE_VOLTAGE = 3.3;

// Default acquisition settings used at startup.
const byte DEFAULT_ANALOG_PIN_INDEX = 3;
const unsigned int DEFAULT_SAMPLE_PERIOD_MS = 500;
const byte DEFAULT_RESOLUTION_BITS = 12;

// Limits accepted by the serial command interface.
const unsigned int MIN_SAMPLE_PERIOD_MS = 10;
const unsigned int MAX_SAMPLE_PERIOD_MS = 10000;
const byte MIN_RESOLUTION_BITS = 9;
const byte MAX_RESOLUTION_BITS = 14;

/*
  Seeed Studio XIAO ESP32S3 Arduino pin map:

    A0/D0 = GPIO1
    A1/D1 = GPIO2
    A2/D2 = GPIO3
    A3/D3 = GPIO4
    A4/D4 = GPIO5
    A5/D5 = GPIO6

  Some ESP32 board packages expose D0..D5 but do not define A0..A5.
  For portability this sketch uses the GPIO numbers directly, while the
  serial protocol still reports the educational names A0..A5.
*/
const int ANALOG_PINS[] = {1, 2, 3, 4, 5, 6};
const byte ANALOG_PIN_COUNT = sizeof(ANALOG_PINS) / sizeof(ANALOG_PINS[0]);

// ---------------------------------------------------------------------------
// Runtime state
// ---------------------------------------------------------------------------

byte analogPinIndex = DEFAULT_ANALOG_PIN_INDEX;
int analogPin = ANALOG_PINS[DEFAULT_ANALOG_PIN_INDEX];

unsigned int samplePeriodMs = DEFAULT_SAMPLE_PERIOD_MS;
byte resolutionBits = DEFAULT_RESOLUTION_BITS;

bool acquisitionEnabled = false;
unsigned long lastSampleTimeMs = 0;

// Serial characters are accumulated here until a line ending is received.
String commandBuffer = "";

// ---------------------------------------------------------------------------
// Arduino entry points
// ---------------------------------------------------------------------------

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);

  // Give the USB serial connection a short time to settle after reset.
  delay(300);

  configureAdc();
  printInfo();
  printStatus();
}

void loop() {
  readSerialCommands();

  if (acquisitionEnabled && isSamplingTime()) {
    lastSampleTimeMs = millis();
    sendSensorSample();
  }
}

// ---------------------------------------------------------------------------
// Hardware configuration
// ---------------------------------------------------------------------------

void configureAdc() {
  analogReadResolution(resolutionBits);
  pinMode(analogPin, INPUT);
}

// ---------------------------------------------------------------------------
// Serial command input
// ---------------------------------------------------------------------------

void readSerialCommands() {
  while (Serial.available() > 0) {
    char incomingChar = (char)Serial.read();

    if (incomingChar == '\n' || incomingChar == '\r') {
      if (commandBuffer.length() > 0) {
        processCommand(commandBuffer);
        commandBuffer = "";
      }
    } else if (isPrintable(incomingChar)) {
      commandBuffer += incomingChar;
    }
  }
}

void processCommand(String command) {
  command.trim();
  command.toUpperCase();
  command = normalizeCommand(command);

  if (command == "START") {
    acquisitionEnabled = true;
    lastSampleTimeMs = millis();
    Serial.println("ACK START");
  } else if (command == "STOP") {
    acquisitionEnabled = false;
    Serial.println("ACK STOP");
  } else if (command.startsWith("SET_PERIOD ")) {
    setSamplePeriod(command.substring(11).toInt());
  } else if (command.startsWith("SET_RESOLUTION ")) {
    setResolution(command.substring(15).toInt());
  } else if (command.startsWith("SET_PIN ")) {
    setAnalogPin(command.substring(8).toInt());
  } else if (command == "STATUS") {
    printStatus();
  } else {
    Serial.print("ERR UNKNOWN_COMMAND ");
    Serial.println(command);
  }
}

/*
  The GUI may send commands manually from the terminal text box. This helper
  makes command parsing tolerant of prefixes or extra text around known tokens.
*/
String normalizeCommand(String command) {
  if (command.indexOf("SET_RESOLUTION ") >= 0) {
    return command.substring(command.indexOf("SET_RESOLUTION "));
  }
  if (command.indexOf("SET_PERIOD ") >= 0) {
    return command.substring(command.indexOf("SET_PERIOD "));
  }
  if (command.indexOf("SET_PIN ") >= 0) {
    return command.substring(command.indexOf("SET_PIN "));
  }
  if (command.indexOf("STATUS") >= 0) {
    return "STATUS";
  }
  if (command.indexOf("START") >= 0) {
    return "START";
  }
  if (command.indexOf("STOP") >= 0) {
    return "STOP";
  }
  return command;
}

// ---------------------------------------------------------------------------
// Command handlers
// ---------------------------------------------------------------------------

void setSamplePeriod(long requestedPeriodMs) {
  if (requestedPeriodMs < MIN_SAMPLE_PERIOD_MS || requestedPeriodMs > MAX_SAMPLE_PERIOD_MS) {
    Serial.println("ERR PERIOD_OUT_OF_RANGE");
    return;
  }

  samplePeriodMs = (unsigned int)requestedPeriodMs;
  Serial.print("ACK SET_PERIOD ");
  Serial.println(samplePeriodMs);
}

void setResolution(long requestedBits) {
  if (requestedBits < MIN_RESOLUTION_BITS || requestedBits > MAX_RESOLUTION_BITS) {
    Serial.println("ERR RESOLUTION_OUT_OF_RANGE");
    return;
  }

  resolutionBits = (byte)requestedBits;
  analogReadResolution(resolutionBits);

  Serial.print("ACK SET_RESOLUTION ");
  Serial.println(resolutionBits);
}

void setAnalogPin(long requestedPinIndex) {
  if (requestedPinIndex < 0 || requestedPinIndex >= ANALOG_PIN_COUNT) {
    Serial.println("ERR PIN_OUT_OF_RANGE");
    return;
  }

  analogPinIndex = (byte)requestedPinIndex;
  analogPin = ANALOG_PINS[analogPinIndex];
  pinMode(analogPin, INPUT);

  Serial.print("ACK SET_PIN A");
  Serial.println(analogPinIndex);
}

// ---------------------------------------------------------------------------
// Sampling
// ---------------------------------------------------------------------------

bool isSamplingTime() {
  return millis() - lastSampleTimeMs >= samplePeriodMs;
}

void sendSensorSample() {
  int rawValue = analogRead(analogPin);
  float voltage = convertRawToVoltage(rawValue);

  Serial.print("DATA t_ms=");
  Serial.print(millis());
  Serial.print(" raw=");
  Serial.print(rawValue);
  Serial.print(" value=");
  Serial.print(voltage, 3);
  Serial.print(" unit=V res=");
  Serial.print(resolutionBits);
  Serial.print(" pin=A");
  Serial.println(analogPinIndex);
}

// ---------------------------------------------------------------------------
// ADC conversion helpers
// ---------------------------------------------------------------------------

int maxAdcValue(byte bits) {
  return (1 << bits) - 1;
}

float convertRawToVoltage(int rawValue) {
  return ADC_REFERENCE_VOLTAGE * rawValue / maxAdcValue(resolutionBits);
}

// ---------------------------------------------------------------------------
// Serial status output
// ---------------------------------------------------------------------------

void printInfo() {
  Serial.println("INFO Seeed Studio XIAO ESP32S3 analog read on A3");
  Serial.println("INFO Commands: START, STOP, SET_PERIOD <ms>, SET_RESOLUTION <bits>, SET_PIN <0..5>, STATUS");
}

void printStatus() {
  Serial.print("STATUS running=");
  Serial.print(acquisitionEnabled ? 1 : 0);
  Serial.print(" period_ms=");
  Serial.print(samplePeriodMs);
  Serial.print(" resolution_bits=");
  Serial.print(resolutionBits);
  Serial.print(" pin=A");
  Serial.println(analogPinIndex);
}
