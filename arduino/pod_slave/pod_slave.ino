/*******************************************************************************
 * PodTrainer - SLAVE Firmware (pod_slave.ino)
 * Target: ESP32-C3 (Arduino Core)
 * Wersja: 2.0
 *
 * Urządzenie podrzędne systemu PodTrainer (Slave, ID: 2-16):
 * - Brak inicjalizacji WiFi/BLE (oszczędność pamięci i energii)
 * - Komunikacja wyłącznie przez NRF24L01 z Masterem (protokół v2.0 z seqId)
 * - Deduplikacja powtarzanych komend Mastera po seqId
 * - Programowy debouncing przycisku (30 ms) + wykrywanie zbocza (anti-hold)
 * - Nieblokujące miganie PING (przerywalne przez CMD_OFF / CMD_LIGHT)
 *
 * WAŻNE: Zmień #define SLAVE_ID przed flashowaniem każdego urządzenia (2-16)!
 ******************************************************************************/

#include <SPI.h>
#include <RF24.h>
#include <nRF24L01.h>

/* ===========================================================================
 *  IDENTYFIKATOR SLAVE'A — ZMIEŃ PRZED KAŻDYM FLASHEM! (Zakres: 2-16)
 * =========================================================================== */
#define SLAVE_ID  2

/* ===========================================================================
 *  SEKCJA 1: DEFINICJE PINÓW (PCB v2.0 — bez pinów strapping ESP32-C3)
 *
 *  UWAGA: Po zmianie pinów w kolejnej rewizji PCB zaktualizuj poniższe #define
 *  w OBU plikach firmware:
 *    1) arduino/pod_master/pod_master.ino  (SEKCJA 1)
 *    2) arduino/pod_slave/pod_slave.ino    (SEKCJA 1)
 * =========================================================================== */
#define PIN_NRF_MISO  3   // SPI MISO → NRF24L01
#define PIN_NRF_MOSI  4   // SPI MOSI → NRF24L01
#define PIN_NRF_SCK   1   // SPI Clock → NRF24L01 (zmiana z GPIO2 w PCB v2.0)
#define PIN_NRF_CSN   0   // SPI Chip Select → NRF24L01 (zmiana z GPIO8 w PCB v2.0)
#define PIN_NRF_CE    7   // Chip Enable → NRF24L01

#define PIN_LED_R     6   // LED Czerwona  (HIGH = włączona)
#define PIN_LED_G     5   // LED Zielona   (HIGH = włączona; zmiana z GPIO9 w PCB v2.0)
#define PIN_LED_B     10  // LED Niebieska (HIGH = włączona)

#define PIN_SWITCH    20  // Przycisk — aktywny LOW (programowy debounce 30 ms)

/* ===========================================================================
 *  SEKCJA 2: KONFIGURACJA NRF24L01 I DEBOUNCE
 * =========================================================================== */
#define NRF_CHANNEL      76
#define NRF_PAYLOAD_SIZE 6
#define NRF_SPI_SPEED    4000000
#define DEBOUNCE_MS      30

// Adresy 5-bajtowe (zgodne z pod_master.ino):
//   Unikalny adres RX tego Slave'a: { 0x10 + SLAVE_ID, 0x35, 0xF0, 0xD3, 0xE7 }
//   Adres TX do Mastera:            { 0x01, 0x35, 0xF0, 0xD3, 0xE7 }
const uint8_t ADDR_SELF[5]      = {(uint8_t)(0x10 + SLAVE_ID), 0x35, 0xF0, 0xD3, 0xE7};
const uint8_t ADDR_TO_MASTER[5] = {0x01, 0x35, 0xF0, 0xD3, 0xE7};

RF24 radio(PIN_NRF_CE, PIN_NRF_CSN, NRF_SPI_SPEED);

/* ===========================================================================
 *  SEKCJA 3: STAŁE I STRUKTURY PROTOKOŁU v2.0
 *  Identyczne z pod_master.ino!
 * =========================================================================== */
#define CMD_PING    10
#define CMD_LIGHT   11
#define CMD_OFF     12

#define EVT_HIT     21
#define EVT_MISS    22

struct __attribute__((packed)) MasterPacket {
  uint8_t  seqId;
  uint8_t  cmdId;
  uint8_t  targetId;
  uint8_t  color;
  uint16_t onTime;
};

struct __attribute__((packed)) SlavePacket {
  uint8_t  seqId;
  uint8_t  eventId;
  uint8_t  slaveId;
  uint16_t reactionTime;
  uint8_t  reserved;
};

static_assert(sizeof(MasterPacket) == NRF_PAYLOAD_SIZE, "MasterPacket musi mieć 6 bajtów");
static_assert(sizeof(SlavePacket)  == NRF_PAYLOAD_SIZE, "SlavePacket musi mieć 6 bajtów");

/* ===========================================================================
 *  SEKCJA 4: STAN SLAVE'A
 * =========================================================================== */
enum SlaveState {
  STATE_IDLE,
  STATE_ACTIVE,
  STATE_PINGING
};

SlaveState    slaveState      = STATE_IDLE;
unsigned long lightStartMs    = 0;
uint16_t      currentOnTime   = 0;
uint8_t       activeSeqId     = 0;
uint8_t       lastCmdSeqId    = 0;

// Stan nieblokującego migania PING
uint8_t       pingStep        = 0;
unsigned long pingLastMs      = 0;

// Stan programowego debouncingu przycisku + anti-hold
int           lastRawBtn      = HIGH;
int           debouncedBtn    = HIGH;
unsigned long lastDebounceMs  = 0;
bool          buttonArmed     = true;

/* ===========================================================================
 *  SEKCJA 5: FUNKCJE POMOCNICZE
 * =========================================================================== */
void setLed(uint8_t colorMask) {
  digitalWrite(PIN_LED_R, (colorMask & 0x01) ? HIGH : LOW);
  digitalWrite(PIN_LED_G, (colorMask & 0x02) ? HIGH : LOW);
  digitalWrite(PIN_LED_B, (colorMask & 0x04) ? HIGH : LOW);
}

void sendResponse(uint8_t seqId, uint8_t eventId, uint16_t reactionTime) {
  SlavePacket pkt;
  pkt.seqId        = seqId;
  pkt.eventId      = eventId;
  pkt.slaveId      = SLAVE_ID;
  pkt.reactionTime = reactionTime;
  pkt.reserved     = 0;

  radio.stopListening();

  // Sprzętowy AutoAck (10 prób w chipie) + do 2 ponowień z losowym jitterem w razie kolizji
  unsigned long t0 = millis();
  bool ack = false;
  for (uint8_t i = 0; i < 3 && !ack; i++) {
    ack = radio.write(&pkt, NRF_PAYLOAD_SIZE);
    if (!ack && i < 2) delayMicroseconds(2000 + (esp_random() % 3000));
  }
  unsigned long dt = millis() - t0;

  radio.startListening();
  Serial.printf("[TX] SEQ=%u EVT=%u RT=%ums (ack=%s, dt=%lums)\n",
                seqId, eventId, reactionTime, ack ? "OK" : "BRAK", dt);
}

/* ===========================================================================
 *  SEKCJA 6: setup()
 * =========================================================================== */
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.printf("\n=== PodTrainer Slave v2.0 (ID=%d) ===\n", SLAVE_ID);

  if (SLAVE_ID < 2 || SLAVE_ID > 16) {
    Serial.println("[BŁĄD] Nieprawidłowe SLAVE_ID! Zakres: 2-16.");
    while (true) { delay(1000); }
  }

  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  pinMode(PIN_SWITCH, INPUT_PULLUP);
  setLed(0x00);

  // Inicjalizacja stanu przycisku
  lastRawBtn     = digitalRead(PIN_SWITCH);
  debouncedBtn   = lastRawBtn;
  lastDebounceMs = millis();
  buttonArmed    = (debouncedBtn == HIGH);

  // Inicjalizacja NRF24L01
  SPI.begin(PIN_NRF_SCK, PIN_NRF_MISO, PIN_NRF_MOSI, -1);
  if (!radio.begin()) {
    Serial.println("[INIT] BŁĄD: NRF24L01 nie znaleziony!");
    while (true) {
      setLed(0x01); delay(150);
      setLed(0x00); delay(150);
    }
  }

  radio.setChannel(NRF_CHANNEL);
  radio.setPALevel(RF24_PA_MAX);           // Maksymalna moc 0 dBm (+12 dB względem PA_LOW!)
  if (!radio.setDataRate(RF24_250KBPS)) {  // Najwyższa czułość -94 dBm (+9 dB względem 1 Mbps!)
    radio.setDataRate(RF24_1MBPS);
  }
  radio.setAutoAck(true);                  // Sprzętowe Enhanced ShockBurst
  radio.disableDynamicPayloads();
  radio.setRetries(6, 15);                 // 1750 us × 15 prób sprzętowych (optymalne dla 250 kbps)
  radio.setCRCLength(RF24_CRC_16);
  radio.setPayloadSize(NRF_PAYLOAD_SIZE);  // Stałe 6 B
  radio.openWritingPipe(ADDR_TO_MASTER);
  radio.openReadingPipe(1, ADDR_SELF);
  radio.startListening();
  delay(50);

  setLed(0x02);
  delay(250);
  setLed(0x00);
  Serial.printf("[INIT] Slave ID=%d gotowy (chip=%d pVar=%d ch=%d pw=%d rate=%d pa=%d crc=%d ack=1)\n",
                SLAVE_ID,
                radio.isChipConnected() ? 1 : 0,
                radio.isPVariant() ? 1 : 0,
                radio.getChannel(),
                radio.getPayloadSize(),
                (int)radio.getDataRate(),
                (int)radio.getPALevel(),
                (int)radio.getCRCLength());

  // Krótki test łącza Slave → Master przy starcie (seqId=0 — Master tylko loguje, nie wpływa na grę)
  sendResponse(0, EVT_HIT, 0);
}

/* ===========================================================================
 *  SEKCJA 7: loop() — NIEBLOKUJĄCA MASZYNA STANÓW
 * =========================================================================== */
void loop() {
  unsigned long now = millis();

  // ═══ KROK 1: Programowy debouncing przycisku + detekcja zbocza ═══
  int rawBtn = digitalRead(PIN_SWITCH);
  if (rawBtn != lastRawBtn) {
    lastDebounceMs = now;
    lastRawBtn = rawBtn;
  }

  bool fellToLow = false;
  if ((now - lastDebounceMs) >= DEBOUNCE_MS) {
    if (rawBtn != debouncedBtn) {
      debouncedBtn = rawBtn;
      if (debouncedBtn == HIGH) {
        buttonArmed = true;
      } else if (debouncedBtn == LOW && buttonArmed) {
        fellToLow   = true;
        buttonArmed = false;
      }
    }
  }

  // ═══ KROK 2: Odbiór pakietów NRF24 (stały rozmiar 6 B + deduplikacja seqId) ═══
  while (radio.available()) {
    MasterPacket pkt;
    radio.read(&pkt, NRF_PAYLOAD_SIZE);

    Serial.printf("[RX RAW] SEQ=%u CMD=%u TARGET=%u COL=0x%02X T=%ums\n",
                  pkt.seqId, pkt.cmdId, pkt.targetId, pkt.color, pkt.onTime);

    // Ignoruj pakiety dla innych podów (bez przerywania pętli loop!)
    if (pkt.targetId != 0 && pkt.targetId != SLAVE_ID) {
      continue;
    }

    // Deduplikacja powtórzonych transmisji Mastera
    if (pkt.seqId != 0 && pkt.seqId == lastCmdSeqId) {
      continue;
    }
    lastCmdSeqId = pkt.seqId;

    Serial.printf("[RX OK] SEQ=%u CMD=%u TARGET=%u COL=0x%02X T=%ums\n",
                  pkt.seqId, pkt.cmdId, pkt.targetId, pkt.color, pkt.onTime);

    switch (pkt.cmdId) {
      case CMD_PING:
        slaveState = STATE_PINGING;
        pingStep   = 0;
        pingLastMs = millis();
        setLed(0x07);
        break;

      case CMD_LIGHT:
        setLed(pkt.color);
        lightStartMs  = millis();
        currentOnTime = pkt.onTime;
        activeSeqId   = pkt.seqId;
        slaveState    = STATE_ACTIVE;
        // Anti-hold: jeśli przycisk jest trzymany przy zapaleniu, wymagaj puszczenia
        buttonArmed   = (debouncedBtn == HIGH);
        fellToLow     = false;
        break;

      case CMD_OFF:
        setLed(0x00);
        slaveState = STATE_IDLE;
        break;
    }
  }

  // ═══ KROK 3: Obsługa nieblokującego migania PING ═══
  if (slaveState == STATE_PINGING) {
    if ((millis() - pingLastMs) >= 200) {
      pingLastMs = millis();
      pingStep++;
      if (pingStep >= 6) {
        setLed(0x00);
        slaveState = STATE_IDLE;
      } else {
        setLed((pingStep % 2 == 0) ? 0x07 : 0x00);
      }
    }
  }

  // ═══ KROK 4: Obsługa stanu ACTIVE (przycisk lub timeout) ═══
  if (slaveState == STATE_ACTIVE) {
    if (fellToLow) {
      uint16_t reaction = (uint16_t)(millis() - lightStartMs);
      setLed(0x00);
      slaveState = STATE_IDLE;
      sendResponse(activeSeqId, EVT_HIT, reaction);
    } else if (currentOnTime > 0 && (millis() - lightStartMs) >= currentOnTime) {
      setLed(0x00);
      slaveState = STATE_IDLE;
      sendResponse(activeSeqId, EVT_MISS, currentOnTime);
    }
  }
}
