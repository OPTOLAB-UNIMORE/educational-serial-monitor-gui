/*
  Arduino Uno R3 real analog read example.

  Connect a sensor or potentiometer to A0 and use the same GUI protocol:
    START
    STOP
    SET_PERIOD <milliseconds>
    SET_PIN <0..5>
    STATUS
*/

const unsigned long SERIAL_BAUD_RATE = 115200;
byte analogPin = A0;
unsigned int samplePeriodMs = 500;
bool acquisitionEnabled = false;
unsigned long lastSampleTimeMs = 0;
String commandBuffer = "";

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  pinMode(analogPin, INPUT);
  Serial.println("INFO Real analog read example");
  printStatus();
}

void loop() {
  readSerialCommands();

  if (acquisitionEnabled && millis() - lastSampleTimeMs >= samplePeriodMs) {
    lastSampleTimeMs = millis();
    sendSample();
  }
}

void readSerialCommands() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\n' || c == '\r') {
      if (commandBuffer.length() > 0) {
        processCommand(commandBuffer);
        commandBuffer = "";
      }
    } else if (isPrintable(c)) {
      commandBuffer += c;
    }
  }
}

void processCommand(String command) {
  command.trim();
  command.toUpperCase();
  command = normalizeCommand(command);

  if (command == "START") {
    acquisitionEnabled = true;
    Serial.println("ACK START");
  } else if (command == "STOP") {
    acquisitionEnabled = false;
    Serial.println("ACK STOP");
  } else if (command.startsWith("SET_PERIOD ")) {
    samplePeriodMs = constrain(command.substring(11).toInt(), 20, 10000);
    Serial.print("ACK SET_PERIOD ");
    Serial.println(samplePeriodMs);
  } else if (command.startsWith("SET_PIN ")) {
    int pinIndex = constrain(command.substring(8).toInt(), 0, 5);
    analogPin = A0 + pinIndex;
    pinMode(analogPin, INPUT);
    Serial.print("ACK SET_PIN A");
    Serial.println(pinIndex);
  } else if (command == "STATUS") {
    printStatus();
  } else {
    Serial.println("ERR UNKNOWN_COMMAND");
  }
}

String normalizeCommand(String command) {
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

void sendSample() {
  int rawValue = analogRead(analogPin);
  float voltage = rawValue * 5.0 / 1023.0;

  Serial.print("DATA t_ms=");
  Serial.print(millis());
  Serial.print(" raw=");
  Serial.print(rawValue);
  Serial.print(" value=");
  Serial.print(voltage, 3);
  Serial.print(" unit=V res=10 pin=A");
  Serial.println(analogPin - A0);
}

void printStatus() {
  Serial.print("STATUS running=");
  Serial.print(acquisitionEnabled ? 1 : 0);
  Serial.print(" period_ms=");
  Serial.print(samplePeriodMs);
  Serial.print(" resolution_bits=10 pin=A");
  Serial.println(analogPin - A0);
}
