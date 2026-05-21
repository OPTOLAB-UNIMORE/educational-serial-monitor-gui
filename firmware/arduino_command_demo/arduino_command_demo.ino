/*
  Arduino Uno R3 command demo.

  This minimal sketch is useful when teaching serial commands before connecting
  a real sensor. It answers GUI commands and periodically sends a counter value.
*/

const unsigned long SERIAL_BAUD_RATE = 115200;
unsigned int samplePeriodMs = 1000;
bool acquisitionEnabled = false;
unsigned long lastSampleTimeMs = 0;
unsigned long counter = 0;
String commandBuffer = "";

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  Serial.println("INFO Command demo ready");
}

void loop() {
  readSerialCommands();

  if (acquisitionEnabled && millis() - lastSampleTimeMs >= samplePeriodMs) {
    lastSampleTimeMs = millis();
    counter++;
    Serial.print("DATA t_ms=");
    Serial.print(millis());
    Serial.print(" raw=");
    Serial.print(counter);
    Serial.print(" value=");
    Serial.print(counter);
    Serial.println(" unit=count res=0 pin=none");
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
  } else if (command == "STATUS") {
    Serial.print("STATUS running=");
    Serial.print(acquisitionEnabled ? 1 : 0);
    Serial.print(" period_ms=");
    Serial.println(samplePeriodMs);
  } else {
    Serial.println("ERR UNKNOWN_COMMAND");
  }
}

String normalizeCommand(String command) {
  if (command.indexOf("SET_PERIOD ") >= 0) {
    return command.substring(command.indexOf("SET_PERIOD "));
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
