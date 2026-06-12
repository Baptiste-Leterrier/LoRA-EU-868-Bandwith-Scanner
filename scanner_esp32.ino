/*
  Passive LoRa packet scanner for the Heltec WiFi LoRa 32 V4.

  Safety properties:
  - Receive-only: this sketch contains no packet-send, beacon, CW, or TX call.
  - Both known V4 FEM TX-select lines (GPIO46 for GC1109 and GPIO5 for
    KCT8103L) are driven LOW before radio setup and repeatedly asserted LOW.
  - RadioLib's SX126x base initialization is used directly so the normal
    SX1262 output-power/PA configuration step is never called.
  - The radio is kept in continuous receive mode except for brief standby
    intervals while changing receive settings.

  Serial output is newline-delimited JSON at 115200 baud. No diagnostic text
  is written to Serial. Initialization/runtime faults are shown on the OLED.

  Required libraries:
  - RadioLib 7.7.1 or newer
  - U8g2
*/

#include <Arduino.h>
#include <RadioLib.h>
#include <SPI.h>
#include <U8g2lib.h>

// --------------------------- User configuration ---------------------------

// false: remain on FIXED_FREQUENCY_MHZ.
// true: scan SCAN_START_MHZ through SCAN_END_MHZ in SCAN_STEP_KHZ steps.
constexpr bool SCAN_ENABLED = true;
constexpr float FIXED_FREQUENCY_MHZ = 869.525f;
constexpr float SCAN_START_MHZ = 863.000f;
constexpr float SCAN_END_MHZ = 870.000f;
constexpr uint32_t SCAN_STEP_KHZ = 200;
constexpr uint32_t CHANNEL_DWELL_MS = 5000;

// Meshtastic LongFast uses 250 kHz, SF11, CR 4/5. Set this to 125.0f when
// scanning a 125 kHz LoRa configuration.
constexpr float LORA_BANDWIDTH_KHZ = 250.0f;
constexpr bool CYCLE_SPREADING_FACTORS = true;
constexpr uint8_t SPREADING_FACTORS[] = {11, 12};

constexpr uint8_t LORA_CODING_RATE_DENOMINATOR = 5;  // 4/5
constexpr uint8_t MESHTASTIC_SYNC_WORD = 0x2B;
constexpr uint16_t MESHTASTIC_PREAMBLE_SYMBOLS = 16;

// ------------------------- Heltec V4 pin mapping --------------------------

constexpr uint8_t RADIO_NSS = 8;
constexpr uint8_t RADIO_SCK = 9;
constexpr uint8_t RADIO_MOSI = 10;
constexpr uint8_t RADIO_MISO = 11;
constexpr uint8_t RADIO_RESET = 12;
constexpr uint8_t RADIO_BUSY = 13;
constexpr uint8_t RADIO_DIO1 = 14;

constexpr uint8_t OLED_SDA = 17;
constexpr uint8_t OLED_SCL = 18;
constexpr uint8_t OLED_RESET = 21;
constexpr uint8_t VEXT_CONTROL = 36;  // Active LOW on the V4 board definition.

// WiFi LoRa 32 V4 external front-end controls. Heltec has shipped both
// GC1109 and KCT8103L FEM revisions; their possible TX selectors are both
// locked LOW so neither revision can enter its transmit path.
constexpr uint8_t FEM_ENABLE = 2;
constexpr uint8_t FEM_POWER = 7;
constexpr uint8_t FEM_GC1109_TX_ENABLE = 46;
constexpr uint8_t FEM_KCT8103L_TX_SELECT = 5;

constexpr float SX1262_TCXO_VOLTAGE = 1.8f;
constexpr size_t MAX_LORA_PACKET_BYTES = 255;

// -------------------------------------------------------------------------

SX1262 radio = new Module(RADIO_NSS, RADIO_DIO1, RADIO_RESET, RADIO_BUSY);
U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(
    U8G2_R0, OLED_RESET, OLED_SCL, OLED_SDA);

volatile bool packetReady = false;
volatile bool retuning = false;
volatile uint32_t packetTimestampMs = 0;

uint32_t totalPackets = 0;
float lastRssi = 0.0f;
float lastSnr = 0.0f;
bool haveLastPacket = false;

size_t frequencyIndex = 0;
size_t spreadingFactorIndex = 0;
float currentFrequencyMhz = SCAN_ENABLED ? SCAN_START_MHZ
                                         : FIXED_FREQUENCY_MHZ;
uint8_t currentSpreadingFactor = SPREADING_FACTORS[0];
uint32_t lastChannelChangeMs = 0;

void IRAM_ATTR onPacketReceived() {
  if (!retuning) {
    packetTimestampMs = millis();
    packetReady = true;
  }
}

void enforceReceiveOnlyHardware() {
  pinMode(FEM_GC1109_TX_ENABLE, OUTPUT);
  digitalWrite(FEM_GC1109_TX_ENABLE, LOW);

  pinMode(FEM_KCT8103L_TX_SELECT, OUTPUT);
  digitalWrite(FEM_KCT8103L_TX_SELECT, LOW);
}

void enableReceiveFrontEnd() {
  enforceReceiveOnlyHardware();

  // Power and enable the V4 front-end so its receive path is available.
  pinMode(FEM_POWER, OUTPUT);
  digitalWrite(FEM_POWER, HIGH);

  pinMode(FEM_ENABLE, OUTPUT);
  digitalWrite(FEM_ENABLE, HIGH);
}

void updateDisplay() {
  char line[32];

  oled.clearBuffer();
  oled.setFont(u8g2_font_6x10_tf);

  snprintf(line, sizeof(line), "Freq: %.3f MHz", currentFrequencyMhz);
  oled.drawStr(0, 12, line);

  snprintf(line, sizeof(line), "Packets: %lu",
           static_cast<unsigned long>(totalPackets));
  oled.drawStr(0, 31, line);

  if (haveLastPacket) {
    snprintf(line, sizeof(line), "RSSI:%.0f SNR:%.1f", lastRssi, lastSnr);
  } else {
    snprintf(line, sizeof(line), "RSSI:-- SNR:--");
  }
  oled.drawStr(0, 50, line);

  oled.sendBuffer();
}

void haltSafely(const char* message, int16_t errorCode) {
  enforceReceiveOnlyHardware();

  oled.clearBuffer();
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawStr(0, 13, "RADIO ERROR");
  oled.drawStr(0, 31, message);

  char codeLine[24];
  snprintf(codeLine, sizeof(codeLine), "Code: %d", errorCode);
  oled.drawStr(0, 49, codeLine);
  oled.sendBuffer();

  while (true) {
    enforceReceiveOnlyHardware();
    delay(1000);
  }
}

void requireRadioSuccess(int16_t state, const char* operation) {
  if (state != RADIOLIB_ERR_NONE) {
    haltSafely(operation, state);
  }
}

void configureReceiveSettings() {
  requireRadioSuccess(radio.setFrequency(currentFrequencyMhz), "set frequency");
  requireRadioSuccess(radio.setBandwidth(LORA_BANDWIDTH_KHZ), "set bandwidth");
  requireRadioSuccess(radio.setSpreadingFactor(currentSpreadingFactor),
                      "set spreading");
  requireRadioSuccess(radio.setCodingRate(LORA_CODING_RATE_DENOMINATOR),
                      "set coding rate");
  requireRadioSuccess(radio.setSyncWord(MESHTASTIC_SYNC_WORD), "set sync word");
  requireRadioSuccess(radio.setPreambleLength(MESHTASTIC_PREAMBLE_SYMBOLS),
                      "set preamble");
  requireRadioSuccess(radio.explicitHeader(), "explicit header");
  requireRadioSuccess(radio.setCRC(2), "enable CRC");
  requireRadioSuccess(radio.invertIQ(false), "standard IQ");
}

void startContinuousReceive() {
  enforceReceiveOnlyHardware();
  requireRadioSuccess(radio.startReceive(), "start receive");
}

void printPacketJson(uint32_t timestampMs, float frequencyMhz, float rssi,
                     float snr, const uint8_t* payload, size_t payloadLength) {
  static constexpr char HEX_DIGITS[] = "0123456789ABCDEF";

  Serial.print(F("{\"timestamp_ms\":"));
  Serial.print(timestampMs);
  Serial.print(F(",\"frequency_mhz\":"));
  Serial.print(frequencyMhz, 3);
  Serial.print(F(",\"rssi\":"));
  Serial.print(rssi, 1);
  Serial.print(F(",\"snr\":"));
  Serial.print(snr, 1);
  Serial.print(F(",\"payload_size_bytes\":"));
  Serial.print(payloadLength);
  Serial.print(F(",\"raw_payload_hex\":\""));

  for (size_t i = 0; i < payloadLength; ++i) {
    Serial.write(HEX_DIGITS[payload[i] >> 4]);
    Serial.write(HEX_DIGITS[payload[i] & 0x0F]);
  }

  Serial.println(F("\"}"));
}

void processReceivedPacket() {
  noInterrupts();
  const bool wasReady = packetReady;
  packetReady = false;
  const uint32_t timestampMs = packetTimestampMs;
  interrupts();

  if (!wasReady) {
    return;
  }

  const float packetFrequencyMhz = currentFrequencyMhz;
  const size_t packetLength = radio.getPacketLength();

  if (packetLength == 0 || packetLength > MAX_LORA_PACKET_BYTES) {
    startContinuousReceive();
    return;
  }

  uint8_t payload[MAX_LORA_PACKET_BYTES];
  const int16_t state = radio.readData(payload, packetLength);

  // Only complete packets with a valid payload CRC are reported.
  if (state == RADIOLIB_ERR_NONE) {
    lastRssi = radio.getRSSI();
    lastSnr = radio.getSNR();
    haveLastPacket = true;
    ++totalPackets;

    printPacketJson(timestampMs, packetFrequencyMhz, lastRssi, lastSnr, payload,
                    packetLength);
    updateDisplay();
  }

  startContinuousReceive();
}

size_t scanFrequencyCount() {
  const uint32_t spanKHz =
      static_cast<uint32_t>((SCAN_END_MHZ - SCAN_START_MHZ) * 1000.0f + 0.5f);
  return (spanKHz / SCAN_STEP_KHZ) + 1;
}

void advanceReceiveSetting() {
  if (SCAN_ENABLED) {
    ++frequencyIndex;
    if (frequencyIndex >= scanFrequencyCount()) {
      frequencyIndex = 0;
      if (CYCLE_SPREADING_FACTORS) {
        spreadingFactorIndex =
            (spreadingFactorIndex + 1) %
            (sizeof(SPREADING_FACTORS) / sizeof(SPREADING_FACTORS[0]));
      }
    }

    currentFrequencyMhz =
        SCAN_START_MHZ +
        (static_cast<float>(frequencyIndex * SCAN_STEP_KHZ) / 1000.0f);
  } else if (CYCLE_SPREADING_FACTORS) {
    spreadingFactorIndex =
        (spreadingFactorIndex + 1) %
        (sizeof(SPREADING_FACTORS) / sizeof(SPREADING_FACTORS[0]));
  }

  currentSpreadingFactor = SPREADING_FACTORS[spreadingFactorIndex];
}

void retuneIfDue() {
  if (!SCAN_ENABLED && !CYCLE_SPREADING_FACTORS) {
    return;
  }

  const uint32_t now = millis();
  if (now - lastChannelChangeMs < CHANNEL_DWELL_MS || packetReady) {
    return;
  }

  retuning = true;
  enforceReceiveOnlyHardware();

  // Standby is used only long enough to change receive parameters.
  requireRadioSuccess(radio.finishReceive(), "finish receive");
  packetReady = false;

  advanceReceiveSetting();
  configureReceiveSettings();

  retuning = false;
  startContinuousReceive();
  lastChannelChangeMs = now;
  updateDisplay();
}

void setup() {
  Serial.begin(115200);

  // Apply the hardware TX interlock before touching the radio.
  enforceReceiveOnlyHardware();
  enableReceiveFrontEnd();

  pinMode(VEXT_CONTROL, OUTPUT);
  digitalWrite(VEXT_CONTROL, LOW);
  delay(20);

  oled.begin();
  updateDisplay();

  SPI.begin(RADIO_SCK, RADIO_MISO, RADIO_MOSI, RADIO_NSS);

  radio.tcxoVoltage = SX1262_TCXO_VOLTAGE;
  radio.useRegulatorLDO = false;

  /*
    Call the receive-capable SX126x base initializer directly. Unlike
    SX1262::begin(), this does not configure output power or the PA. It still
    performs reset, TCXO setup, LoRa packet-engine setup, CRC setup, and DIO2
    RF-switch setup.
  */
  requireRadioSuccess(
      radio.SX126x::begin(LORA_CODING_RATE_DENOMINATOR,
                          MESHTASTIC_SYNC_WORD,
                          MESHTASTIC_PREAMBLE_SYMBOLS),
      "radio init");

  configureReceiveSettings();
  radio.setPacketReceivedAction(onPacketReceived);
  startContinuousReceive();

  lastChannelChangeMs = millis();
  updateDisplay();
}

void loop() {
  enforceReceiveOnlyHardware();
  processReceivedPacket();
  retuneIfDue();
  delay(1);
}
