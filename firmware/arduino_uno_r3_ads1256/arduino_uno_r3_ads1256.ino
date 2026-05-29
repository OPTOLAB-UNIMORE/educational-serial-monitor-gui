/*
  Arduino Uno R3 + ADS1256 firmware for the Educational Serial GUI.

  Collegamenti:
    ADS1256 CS   -> Arduino D10
    ADS1256 DRDY -> Arduino D9
    ADS1256 RST  -> Arduino D8
    ADS1256 DIN  -> Arduino D11 / MOSI
    ADS1256 DOUT -> Arduino D12 / MISO
    ADS1256 SCLK -> Arduino D13 / SCK
    ADS1256 GND  -> Arduino GND

  Ingressi:
    La GUI mostra ADS1..ADS8.
    Nel firmware questi diventano SET_PIN 0..7.
    SET_PIN 0 legge ADS1256 AIN0, SET_PIN 7 legge ADS1256 AIN7.
    Il riferimento negativo e' AINCOM.

  Protocollo seriale accettato dalla GUI:
    START                  avvia l'invio periodico di campioni
    STOP                   ferma l'invio periodico
    SET_PERIOD <ms>        imposta il periodo di campionamento GUI
    SET_RESOLUTION <8..24> imposta quanti bit riportare nel campo raw
    SET_PIN <0..7>         seleziona ADS1..ADS8
    ADS_TEST_READ          legge registri ADS1256 e un campione
    ADS_TEST_WRITE         verifica scrittura/lettura del registro DRATE
    STATUS                 stampa lo stato del firmware

  Nota sulla risoluzione:
    L'ADS1256 converte sempre a 24 bit. Il comando SET_RESOLUTION non cambia
    l'hardware: scala solo il campo raw per lezioni o confronti. Il campo
    raw24 resta sempre il dato originale a 24 bit.

  Nota sulla tensione:
    A PGA=1 il fondo scala differenziale dell'ADS1256 e' +/- 2*VREF.
    Con VREF=2.5 V, un ingresso single-ended rispetto ad AINCOM=GND va
    circa da 0 a 5 V nella meta' positiva del convertitore bipolare.
*/

#include <SPI.h>

// ---------------------------------------------------------------------------
// Configurazione generale
// ---------------------------------------------------------------------------

const unsigned long SERIAL_BAUD_RATE = 115200;

const int PIN_CS = 10;
const int PIN_DRDY = 9;
const int PIN_RST = 8;

const float ADS1256_VREF = 2.5;
const byte ADS1256_PGA = 1;

const byte DEFAULT_ADS_CHANNEL = 0;
const unsigned int DEFAULT_SAMPLE_PERIOD_MS = 100;
const byte DEFAULT_RESOLUTION_BITS = 24;

const unsigned int MIN_SAMPLE_PERIOD_MS = 10;
const unsigned int MAX_SAMPLE_PERIOD_MS = 10000;
const byte MIN_RESOLUTION_BITS = 8;
const byte MAX_RESOLUTION_BITS = 24;

const byte DEFAULT_ADS_SPI_MODE = SPI_MODE1;
const unsigned long ADS_DRDY_TIMEOUT_MS = 1000;

// ---------------------------------------------------------------------------
// Comandi e registri ADS1256
// ---------------------------------------------------------------------------

#define CMD_WAKEUP  0x00
#define CMD_RDATA   0x01
#define CMD_RREG    0x10
#define CMD_WREG    0x50
#define CMD_SYNC    0xFC
#define CMD_RESET   0xFE
#define CMD_SELFCAL 0xF0

#define REG_STATUS 0x00
#define REG_MUX    0x01
#define REG_ADCON  0x02
#define REG_DRATE  0x03

// ---------------------------------------------------------------------------
// Stato del firmware
// ---------------------------------------------------------------------------

byte adsChannel = DEFAULT_ADS_CHANNEL;
unsigned int samplePeriodMs = DEFAULT_SAMPLE_PERIOD_MS;
byte resolutionBits = DEFAULT_RESOLUTION_BITS;
bool acquisitionEnabled = false;
unsigned long lastSampleTimeMs = 0;
String commandBuffer = "";
byte adsSpiMode = DEFAULT_ADS_SPI_MODE;

// ---------------------------------------------------------------------------
// Arduino entry points
// ---------------------------------------------------------------------------

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);

  pinMode(PIN_CS, OUTPUT);
  pinMode(PIN_RST, OUTPUT);
  pinMode(PIN_DRDY, INPUT);
  csHigh();

  SPI.begin();

  resetADS1256();
  detectSpiMode();
  configureADS1256();

  printInfo();
  printStatus();
}

void loop() {
  readSerialCommands();

  if (acquisitionEnabled && millis() - lastSampleTimeMs >= samplePeriodMs) {
    lastSampleTimeMs = millis();
    sendSample();
  }
}

// ---------------------------------------------------------------------------
// Lettura e gestione comandi seriali
// ---------------------------------------------------------------------------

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
    setAdsChannel(command.substring(8).toInt());
  } else if (command == "ADS_TEST_READ") {
    testAdsRead();
  } else if (command == "ADS_TEST_WRITE") {
    testAdsWrite();
  } else if (command == "STATUS") {
    printStatus();
  } else {
    Serial.print("ERR UNKNOWN_COMMAND ");
    Serial.println(command);
  }
}

String normalizeCommand(String command) {
  /*
    La GUI stampa nel terminale righe tipo "TX 12:34:56 | START".
    Questa funzione rende il firmware tollerante: se nella stringa compare
    un comando valido, usa solo quella parte.
  */
  if (command.indexOf("SET_RESOLUTION ") >= 0) {
    return command.substring(command.indexOf("SET_RESOLUTION "));
  }
  if (command.indexOf("SET_PERIOD ") >= 0) {
    return command.substring(command.indexOf("SET_PERIOD "));
  }
  if (command.indexOf("SET_PIN ") >= 0) {
    return command.substring(command.indexOf("SET_PIN "));
  }
  if (command.indexOf("ADS_TEST_READ") >= 0) {
    return "ADS_TEST_READ";
  }
  if (command.indexOf("ADS_TEST_WRITE") >= 0) {
    return "ADS_TEST_WRITE";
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
// Comandi della GUI
// ---------------------------------------------------------------------------

void setSamplePeriod(long requestedPeriodMs) {
  if (requestedPeriodMs < MIN_SAMPLE_PERIOD_MS || requestedPeriodMs > MAX_SAMPLE_PERIOD_MS) {
    Serial.println("ERR PERIOD_OUT_OF_RANGE");
    return;
  }

  samplePeriodMs = (unsigned int)requestedPeriodMs;
  configureDataRate();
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

void setAdsChannel(long requestedChannel) {
  if (requestedChannel < 0 || requestedChannel > 7) {
    Serial.println("ERR PIN_OUT_OF_RANGE");
    return;
  }

  adsChannel = (byte)requestedChannel;
  selectAdsChannel(adsChannel);
  Serial.print("ACK SET_PIN ADS");
  Serial.println(adsChannel + 1);
}

void testAdsRead() {
  detectSpiMode();

  byte statusReg = readRegister(REG_STATUS);
  byte muxReg = readRegister(REG_MUX);
  byte adconReg = readRegister(REG_ADCON);
  byte drateReg = readRegister(REG_DRATE);
  long raw24 = readADS1256();

  if (looksLikeMissingAds(statusReg, muxReg, adconReg, drateReg)) {
    Serial.print("ERR ADS_TEST_READ ");
  } else {
    Serial.print("ACK ADS_TEST_READ ");
  }

  printSpiMode();
  printRegister(" status=0x", statusReg);
  printRegister(" mux=0x", muxReg);
  printRegister(" adcon=0x", adconReg);
  printRegister(" drate=0x", drateReg);
  Serial.print(" raw24=");
  Serial.println(raw24);
}

void testAdsWrite() {
  /*
    Test reale di comunicazione SPI: scrive due valori noti in DRATE e li
    rilegge. Se MISO resta a zero o scollegato, ok=0.
  */
  detectSpiMode();

  const byte testValueA = 0x23;
  const byte testValueB = 0x82;
  byte oldDrate = readRegister(REG_DRATE);

  writeRegister(REG_DRATE, testValueA);
  byte readbackA = readRegister(REG_DRATE);
  writeRegister(REG_DRATE, testValueB);
  byte readbackB = readRegister(REG_DRATE);

  configureDataRate();

  bool ok = readbackA == testValueA && readbackB == testValueB;
  Serial.print(ok ? "ACK ADS_TEST_WRITE " : "ERR ADS_TEST_WRITE ");
  printSpiMode();
  printRegister(" drate_before=0x", oldDrate);
  printRegister(" wrote_a=0x", testValueA);
  printRegister(" read_a=0x", readbackA);
  printRegister(" wrote_b=0x", testValueB);
  printRegister(" read_b=0x", readbackB);
  Serial.print(" ok=");
  Serial.println(ok ? 1 : 0);
}

void sendSample() {
  long raw24 = readADS1256();
  long rawScaled = scaleRawToResolution(raw24);
  float voltage = raw24ToVoltage(raw24);

  Serial.print("DATA t_ms=");
  Serial.print(millis());
  Serial.print(" raw=");
  Serial.print(rawScaled);
  Serial.print(" raw24=");
  Serial.print(raw24);
  Serial.print(" value=");
  Serial.print(voltage, 6);
  Serial.print(" unit=V res=");
  Serial.print(resolutionBits);
  Serial.print(" pin=ADS");
  Serial.println(adsChannel + 1);
}

// ---------------------------------------------------------------------------
// Configurazione ADS1256
// ---------------------------------------------------------------------------

void resetADS1256() {
  digitalWrite(PIN_RST, HIGH);
  delay(10);
  digitalWrite(PIN_RST, LOW);
  delay(10);
  digitalWrite(PIN_RST, HIGH);
  delay(100);

  sendCommand(CMD_RESET);
  delay(10);
}

void configureADS1256() {
  writeRegister(REG_STATUS, 0x01); // MSB first, input buffer spento.
  writeRegister(REG_ADCON, 0x00);  // Clock out spento, sensor detect spento, PGA=1.
  selectAdsChannel(adsChannel);
  configureDataRate();
}

void configureDataRate() {
  writeRegister(REG_DRATE, dataRateCodeForPeriod(samplePeriodMs));
  sendCommand(CMD_SELFCAL);
  waitDRDY(ADS_DRDY_TIMEOUT_MS);
}

byte dataRateCodeForPeriod(unsigned int periodMs) {
  /*
    Il periodo GUI e' il ritmo con cui Arduino stampa i campioni.
    Qui scegliamo anche un data-rate ADS1256 coerente, senza inseguire
    tutte le possibili velocita' del chip.
  */
  if (periodMs >= 200) {
    return 0x13; // 5 SPS
  }
  if (periodMs >= 100) {
    return 0x23; // 10 SPS
  }
  if (periodMs >= 34) {
    return 0x63; // 30 SPS
  }
  if (periodMs >= 17) {
    return 0x72; // 60 SPS
  }
  return 0x82; // 100 SPS
}

void selectAdsChannel(byte channel) {
  // MUX: nibble alto = ingresso positivo, nibble basso = AINCOM.
  writeRegister(REG_MUX, (channel << 4) | 0x08);
  sendCommand(CMD_SYNC);
  sendCommand(CMD_WAKEUP);
}

// ---------------------------------------------------------------------------
// Letture ADS1256 e accesso SPI
// ---------------------------------------------------------------------------

long readADS1256() {
  if (!waitDRDY(ADS_DRDY_TIMEOUT_MS)) {
    Serial.println("ERR ADS_DRDY_TIMEOUT");
    return 0;
  }

  beginAdsTransaction();
  csLow();
  SPI.transfer(CMD_RDATA);
  adsDelay();

  unsigned long b0 = SPI.transfer(0xFF);
  unsigned long b1 = SPI.transfer(0xFF);
  unsigned long b2 = SPI.transfer(0xFF);
  csHigh();
  SPI.endTransaction();

  long value = (b0 << 16) | (b1 << 8) | b2;
  if (value & 0x800000) {
    value |= 0xFF000000; // Estensione del segno da 24 a 32 bit.
  }
  return value;
}

byte readRegister(byte reg) {
  beginAdsTransaction();
  csLow();
  SPI.transfer(CMD_RREG | reg);
  SPI.transfer(0x00);
  adsDelay();
  byte value = SPI.transfer(0xFF);
  csHigh();
  SPI.endTransaction();
  return value;
}

void writeRegister(byte reg, byte value) {
  beginAdsTransaction();
  csLow();
  SPI.transfer(CMD_WREG | reg);
  SPI.transfer(0x00);
  SPI.transfer(value);
  adsDelay();
  csHigh();
  SPI.endTransaction();
}

void sendCommand(byte command) {
  beginAdsTransaction();
  csLow();
  SPI.transfer(command);
  adsDelay();
  csHigh();
  SPI.endTransaction();
}

bool waitDRDY(unsigned long timeoutMs) {
  unsigned long t0 = millis();
  while (digitalRead(PIN_DRDY) == HIGH) {
    if (millis() - t0 > timeoutMs) {
      return false;
    }
  }
  return true;
}

void beginAdsTransaction() {
  SPI.beginTransaction(SPISettings(100000, MSBFIRST, adsSpiMode));
}

void detectSpiMode() {
  adsSpiMode = SPI_MODE1;
  if (probeSpiMode(SPI_MODE1)) {
    return;
  }

  if (probeSpiMode(SPI_MODE0)) {
    adsSpiMode = SPI_MODE0;
  }
}

bool probeSpiMode(byte mode) {
  adsSpiMode = mode;

  writeRegister(REG_DRATE, 0x23);
  byte readbackA = readRegister(REG_DRATE);
  writeRegister(REG_DRATE, 0x82);
  byte readbackB = readRegister(REG_DRATE);
  writeRegister(REG_DRATE, dataRateCodeForPeriod(samplePeriodMs));

  return readbackA == 0x23 && readbackB == 0x82;
}

bool looksLikeMissingAds(byte statusReg, byte muxReg, byte adconReg, byte drateReg) {
  return statusReg == 0x00 && muxReg == 0x00 && adconReg == 0x00 && drateReg == 0x00;
}

void csLow() {
  digitalWrite(PIN_CS, LOW);
}

void csHigh() {
  digitalWrite(PIN_CS, HIGH);
}

void adsDelay() {
  delayMicroseconds(10);
}

// ---------------------------------------------------------------------------
// Conversioni numeriche e messaggi di stato
// ---------------------------------------------------------------------------

long scaleRawToResolution(long raw24) {
  if (resolutionBits >= 24) {
    return raw24;
  }

  byte shiftBits = 24 - resolutionBits;
  long divisor = 1L << shiftBits;
  return raw24 / divisor;
}

float raw24ToVoltage(long raw24) {
  return (2.0 * ADS1256_VREF * raw24) / (8388607.0 * ADS1256_PGA);
}

void printInfo() {
  Serial.println("INFO Arduino Uno R3 ADS1256 analog read");
  Serial.println("INFO Commands: START, STOP, SET_PERIOD <ms>, SET_RESOLUTION <8..24>, SET_PIN <0..7>, ADS_TEST_READ, ADS_TEST_WRITE, STATUS");
  Serial.println("INFO GUI ADS1..ADS8 map to ADS1256 AIN0..AIN7 with AINCOM as negative input");
}

void printStatus() {
  Serial.print("STATUS running=");
  Serial.print(acquisitionEnabled ? 1 : 0);
  Serial.print(" period_ms=");
  Serial.print(samplePeriodMs);
  Serial.print(" resolution_bits=");
  Serial.print(resolutionBits);
  Serial.print(" pin=ADS");
  Serial.print(adsChannel + 1);
  Serial.print(" ");
  printSpiMode();
  printRegister(" drate=0x", readRegister(REG_DRATE));
  Serial.println();
}

void printSpiMode() {
  Serial.print("spi_mode=");
  Serial.print(adsSpiMode == SPI_MODE1 ? 1 : 0);
}

void printRegister(const char *label, byte value) {
  Serial.print(label);
  printHexByte(value);
}

void printHexByte(byte value) {
  if (value < 16) {
    Serial.print("0");
  }
  Serial.print(value, HEX);
}
