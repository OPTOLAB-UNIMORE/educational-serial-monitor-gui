/*
  Arduino Uno R3 + ADS1256 per Educational Serial GUI

  Collegamenti minimi:
    ADS1256 CS   -> D10
    ADS1256 DRDY -> D9
    ADS1256 RST  -> D8
    ADS1256 DIN  -> D11 / MOSI
    ADS1256 DOUT -> D12 / MISO
    ADS1256 SCLK -> D13 / SCK
    ADS1256 GND  -> GND Arduino

  La GUI mostra ADS1..ADS8.
  Il firmware riceve SET_PIN 0..7:
    SET_PIN 0 -> ADS1 -> AIN0
    SET_PIN 7 -> ADS8 -> AIN7
  Tutte le letture sono single-ended: AINx positivo, AINCOM negativo.

  Comandi seriali:
    START
    STOP
    SET_PERIOD <10..10000>
    SET_RESOLUTION <8..24>
    SET_PIN <0..7>
    ADS_TEST_READ
    ADS_TEST_WRITE
    STATUS

  Nota didattica:
    L'ADS1256 converte sempre a 24 bit. SET_RESOLUTION non cambia il chip:
    serve solo a scalare il campo "raw" inviato alla GUI. Il campo "raw24"
    resta sempre la lettura originale a 24 bit.

  Conversione in volt:
    a PGA=1 il range differenziale e' +/- 2*VREF.
    Con VREF=2.5 V, raw24=8388607 corrisponde a circa +5 V.
*/

#include <SPI.h>

// ------------------------- Pin e parametri base ---------------------------

const int PIN_CS = 10;
const int PIN_DRDY = 9;
const int PIN_RST = 8;

const unsigned long SERIAL_BAUD_RATE = 115200;
const unsigned long DRDY_TIMEOUT_MS = 1000;

const float ADS1256_VREF = 2.5;
const byte ADS1256_PGA = 1;

// ------------------------- Comandi ADS1256 --------------------------------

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

// ------------------------- Stato del programma ----------------------------

byte adsChannel = 0;                  // 0..7 = AIN0..AIN7
byte resolutionBits = 24;             // 8..24, solo per scalare raw
byte adsSpiMode = SPI_MODE1;          // molti moduli ADS1256 usano MODE1

unsigned int samplePeriodMs = 100;
unsigned long lastSampleTimeMs = 0;

bool acquisitionEnabled = false;
String commandBuffer = "";

// ------------------------- Setup e loop -----------------------------------

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);

  pinMode(PIN_CS, OUTPUT);
  pinMode(PIN_RST, OUTPUT);
  pinMode(PIN_DRDY, INPUT);
  digitalWrite(PIN_CS, HIGH);

  SPI.begin();

  // Reset hardware: porta RST basso e poi alto.
  digitalWrite(PIN_RST, HIGH);
  delay(10);
  digitalWrite(PIN_RST, LOW);
  delay(10);
  digitalWrite(PIN_RST, HIGH);
  delay(100);

  sendAdsCommand(CMD_RESET);
  delay(10);

  detectSpiMode();
  configureADS1256();

  Serial.println("INFO Arduino Uno R3 ADS1256 analog read");
  Serial.println("INFO Commands: START, STOP, SET_PERIOD <ms>, SET_RESOLUTION <8..24>, SET_PIN <0..7>, ADS_TEST_READ, ADS_TEST_WRITE, STATUS");
  Serial.println("INFO GUI ADS1..ADS8 map to ADS1256 AIN0..AIN7 with AINCOM as negative input");
  printStatus();
}

void loop() {
  readSerialCommands();

  if (acquisitionEnabled && millis() - lastSampleTimeMs >= samplePeriodMs) {
    lastSampleTimeMs = millis();
    sendSample();
  }
}

// ------------------------- Protocollo seriale GUI -------------------------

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
    testRead();
  } else if (command == "ADS_TEST_WRITE") {
    testWrite();
  } else if (command == "STATUS") {
    printStatus();
  } else {
    Serial.print("ERR UNKNOWN_COMMAND ");
    Serial.println(command);
  }
}

void setSamplePeriod(long requestedMs) {
  if (requestedMs < 10 || requestedMs > 10000) {
    Serial.println("ERR PERIOD_OUT_OF_RANGE");
    return;
  }

  samplePeriodMs = (unsigned int)requestedMs;
  configureDataRate();

  Serial.print("ACK SET_PERIOD ");
  Serial.println(samplePeriodMs);
}

void setResolution(long requestedBits) {
  if (requestedBits < 8 || requestedBits > 24) {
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

// ------------------------- Campionamento ----------------------------------

void sendSample() {
  long raw24 = readADS1256();

  // Scala solo il valore didattico "raw"; non tocca il valore fisico.
  long raw = raw24;
  if (resolutionBits < 24) {
    raw = raw24 / (1L << (24 - resolutionBits));
  }

  float voltage = (2.0 * ADS1256_VREF * raw24) / (8388607.0 * ADS1256_PGA);

  Serial.print("DATA t_ms=");
  Serial.print(millis());
  Serial.print(" raw=");
  Serial.print(raw);
  Serial.print(" raw24=");
  Serial.print(raw24);
  Serial.print(" value=");
  Serial.print(voltage, 6);
  Serial.print(" unit=V res=");
  Serial.print(resolutionBits);
  Serial.print(" pin=ADS");
  Serial.println(adsChannel + 1);
}

long readADS1256() {
  // DRDY basso significa: nuova conversione pronta.
  if (!waitDRDY()) {
    Serial.println("ERR ADS_DRDY_TIMEOUT");
    return 0;
  }

  SPI.beginTransaction(SPISettings(100000, MSBFIRST, adsSpiMode));
  digitalWrite(PIN_CS, LOW);
  SPI.transfer(CMD_RDATA);
  delayMicroseconds(10);

  unsigned long b0 = SPI.transfer(0xFF);
  unsigned long b1 = SPI.transfer(0xFF);
  unsigned long b2 = SPI.transfer(0xFF);
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();

  // L'ADS1256 restituisce un numero signed a 24 bit in complemento a due.
  long value = (b0 << 16) | (b1 << 8) | b2;
  if (value & 0x800000) {
    value |= 0xFF000000; // Estensione del segno a 32 bit.
  }
  return value;
}

// ------------------------- Configurazione ADS1256 -------------------------

void configureADS1256() {
  // STATUS=0x01: ordine MSB first, buffer di ingresso disabilitato.
  writeRegister(REG_STATUS, 0x01);

  // ADCON=0x00: PGA=1. Questa scelta mantiene il range +/- 2*VREF.
  writeRegister(REG_ADCON, 0x00);

  selectAdsChannel(adsChannel);
  configureDataRate();
}

void selectAdsChannel(byte channel) {
  // Registro MUX: nibble alto = AIN positivo, nibble basso = AIN negativo.
  // 0x08 seleziona AINCOM come ingresso negativo.
  writeRegister(REG_MUX, (channel << 4) | 0x08);

  // Dopo il cambio canale, SYNC/WAKEUP fa ripartire la conversione.
  sendAdsCommand(CMD_SYNC);
  sendAdsCommand(CMD_WAKEUP);
}

void configureDataRate() {
  writeRegister(REG_DRATE, dataRateCodeForPeriod(samplePeriodMs));

  // SELFCAL ricalibra offset/gain interni dopo una variazione di setup.
  sendAdsCommand(CMD_SELFCAL);
  waitDRDY();
}

byte dataRateCodeForPeriod(unsigned int periodMs) {
  // Scelta volutamente semplice: pochi data-rate ADS coerenti col periodo GUI.
  if (periodMs >= 200) return 0x13; // 5 SPS
  if (periodMs >= 100) return 0x23; // 10 SPS
  if (periodMs >= 34) return 0x63;  // 30 SPS
  if (periodMs >= 17) return 0x72;  // 60 SPS
  return 0x82;                      // 100 SPS
}

// ------------------------- Test didattici ---------------------------------

void testRead() {
  detectSpiMode();

  byte statusReg = readRegister(REG_STATUS);
  byte muxReg = readRegister(REG_MUX);
  byte adconReg = readRegister(REG_ADCON);
  byte drateReg = readRegister(REG_DRATE);
  long raw24 = readADS1256();

  // Tutti zeri spesso significa MISO scollegato, CS errato o ADS non alimentato.
  bool missing = statusReg == 0 && muxReg == 0 && adconReg == 0 && drateReg == 0;
  Serial.print(missing ? "ERR ADS_TEST_READ " : "ACK ADS_TEST_READ ");
  Serial.print("spi_mode=");
  Serial.print(adsSpiMode == SPI_MODE1 ? 1 : 0);
  Serial.print(" status=0x");
  printHexByte(statusReg);
  Serial.print(" mux=0x");
  printHexByte(muxReg);
  Serial.print(" adcon=0x");
  printHexByte(adconReg);
  Serial.print(" drate=0x");
  printHexByte(drateReg);
  Serial.print(" raw24=");
  Serial.println(raw24);
}

void testWrite() {
  detectSpiMode();

  byte oldDrate = readRegister(REG_DRATE);

  // Scrivo due valori noti e li rileggo: e' il test SPI piu' immediato.
  writeRegister(REG_DRATE, 0x23);
  byte readA = readRegister(REG_DRATE);
  writeRegister(REG_DRATE, 0x82);
  byte readB = readRegister(REG_DRATE);

  configureDataRate();

  bool ok = readA == 0x23 && readB == 0x82;
  Serial.print(ok ? "ACK ADS_TEST_WRITE " : "ERR ADS_TEST_WRITE ");
  Serial.print("spi_mode=");
  Serial.print(adsSpiMode == SPI_MODE1 ? 1 : 0);
  Serial.print(" drate_before=0x");
  printHexByte(oldDrate);
  Serial.print(" wrote_a=0x23 read_a=0x");
  printHexByte(readA);
  Serial.print(" wrote_b=0x82 read_b=0x");
  printHexByte(readB);
  Serial.print(" ok=");
  Serial.println(ok ? 1 : 0);
}

// ------------------------- SPI di basso livello ---------------------------

byte readRegister(byte reg) {
  SPI.beginTransaction(SPISettings(100000, MSBFIRST, adsSpiMode));
  digitalWrite(PIN_CS, LOW);
  SPI.transfer(CMD_RREG | reg);
  SPI.transfer(0x00); // Numero di registri da leggere meno 1: qui leggiamo 1.
  delayMicroseconds(10);
  byte value = SPI.transfer(0xFF);
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
  return value;
}

void writeRegister(byte reg, byte value) {
  SPI.beginTransaction(SPISettings(100000, MSBFIRST, adsSpiMode));
  digitalWrite(PIN_CS, LOW);
  SPI.transfer(CMD_WREG | reg);
  SPI.transfer(0x00); // Numero di registri da scrivere meno 1: qui scriviamo 1.
  SPI.transfer(value);
  delayMicroseconds(10);
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
}

void sendAdsCommand(byte command) {
  SPI.beginTransaction(SPISettings(100000, MSBFIRST, adsSpiMode));
  digitalWrite(PIN_CS, LOW);
  SPI.transfer(command);
  delayMicroseconds(10);
  digitalWrite(PIN_CS, HIGH);
  SPI.endTransaction();
}

bool waitDRDY() {
  unsigned long startMs = millis();
  while (digitalRead(PIN_DRDY) == HIGH) {
    if (millis() - startMs > DRDY_TIMEOUT_MS) {
      return false;
    }
  }
  return true;
}

void detectSpiMode() {
  // Alcuni moduli ADS1256 lavorano in MODE1, altri esempi online usano MODE0.
  // Provo entrambi scrivendo/rileggendo DRATE.
  adsSpiMode = SPI_MODE1;
  if (probeSpiMode()) return;

  adsSpiMode = SPI_MODE0;
  if (probeSpiMode()) return;

  adsSpiMode = SPI_MODE1; // fallback: mantiene il default dichiarato sopra.
}

bool probeSpiMode() {
  writeRegister(REG_DRATE, 0x23);
  byte readA = readRegister(REG_DRATE);
  writeRegister(REG_DRATE, 0x82);
  byte readB = readRegister(REG_DRATE);
  writeRegister(REG_DRATE, dataRateCodeForPeriod(samplePeriodMs));

  return readA == 0x23 && readB == 0x82;
}

// ------------------------- Messaggi utili ---------------------------------

void printStatus() {
  Serial.print("STATUS running=");
  Serial.print(acquisitionEnabled ? 1 : 0);
  Serial.print(" period_ms=");
  Serial.print(samplePeriodMs);
  Serial.print(" resolution_bits=");
  Serial.print(resolutionBits);
  Serial.print(" pin=ADS");
  Serial.print(adsChannel + 1);
  Serial.print(" spi_mode=");
  Serial.print(adsSpiMode == SPI_MODE1 ? 1 : 0);
  Serial.print(" drate=0x");
  printHexByte(readRegister(REG_DRATE));
  Serial.println();
}

void printHexByte(byte value) {
  if (value < 16) Serial.print("0");
  Serial.print(value, HEX);
}
