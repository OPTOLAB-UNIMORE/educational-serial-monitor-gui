/*
  Arduino Uno R3 serial sensor simulator.

  This sketch is designed for teaching serial communication with a Python/PySide6 GUI.
  It simulates an analog sensor signal, but the readAnalogSensor() function is already
  structured so it can be replaced with a real analogRead() from A0 or another pin.

  Serial commands accepted from the GUI:
    START
    STOP
    SET_PERIOD <milliseconds>
    SET_RESOLUTION <bits>
    SET_PIN <analog_pin_number>
    STATUS

  Example output:
    DATA t_ms=1234 raw=512 value=2.502 unit=V res=10 pin=A0
*/

const unsigned long SERIAL_BAUD_RATE = 115200;
const byte DEFAULT_ANALOG_PIN = A0;
const unsigned int DEFAULT_SAMPLE_PERIOD_MS = 500;
const byte DEFAULT_RESOLUTION_BITS = 10;

const unsigned int MIN_SAMPLE_PERIOD_MS = 20;
const unsigned int MAX_SAMPLE_PERIOD_MS = 10000;
const byte MIN_RESOLUTION_BITS = 8;
const byte MAX_RESOLUTION_BITS = 12;

byte analogPin = DEFAULT_ANALOG_PIN;
unsigned int samplePeriodMs = DEFAULT_SAMPLE_PERIOD_MS;
byte resolutionBits = DEFAULT_RESOLUTION_BITS;
bool acquisitionEnabled = false;
unsigned long lastSampleTimeMs = 0;
String commandBuffer = "";

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  while (!Serial) {
    ; // Wait for serial connection on boards that need it.
  }

  pinMode(analogPin, INPUT);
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
  Serial.print("ACK SET_RESOLUTION ");
  Serial.println(resolutionBits);
}

void setAnalogPin(long requestedPinIndex) {
  if (requestedPinIndex < 0 || requestedPinIndex > 5) {
    Serial.println("ERR PIN_OUT_OF_RANGE");
    return;
  }

  analogPin = A0 + (byte)requestedPinIndex;
  pinMode(analogPin, INPUT);
  Serial.print("ACK SET_PIN A");
  Serial.println(requestedPinIndex);
}

bool isSamplingTime() {
  return millis() - lastSampleTimeMs >= samplePeriodMs;
}

void sendSensorSample() {
  int rawValue = readAnalogSensor();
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
  Serial.println(analogPin - A0);
}

int readAnalogSensor() {
  /*
    Simulated analog signal.

    To use a real sensor, replace the body of this function with:
      return scaleAdcValue(analogRead(analogPin), 10, resolutionBits);

    Arduino Uno R3 has a 10-bit ADC, so analogRead() returns 0..1023.
  */

  unsigned long t = millis();
  float slowWave = 0.5 + 0.45 * sin(2.0 * PI * t / 5000.0);
  float fastWave = 0.05 * sin(2.0 * PI * t / 700.0);
  float normalizedSignal = constrain(slowWave + fastWave, 0.0, 1.0);
  int maxValue = maxAdcValue(resolutionBits);

  return (int)(normalizedSignal * maxValue);
}

int scaleAdcValue(int rawValue, byte sourceBits, byte targetBits) {
  long sourceMax = maxAdcValue(sourceBits);
  long targetMax = maxAdcValue(targetBits);
  return (int)((long)rawValue * targetMax / sourceMax);
}

int maxAdcValue(byte bits) {
  return (1 << bits) - 1;
}

float convertRawToVoltage(int rawValue) {
  return 5.0 * rawValue / maxAdcValue(resolutionBits);
}

void printInfo() {
  Serial.println("INFO Arduino Uno R3 sensor simulator");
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
  Serial.println(analogPin - A0);
}
