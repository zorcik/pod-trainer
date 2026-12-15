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
 *  SEKCJA 1: DEFINICJE PINÓW (ZMIANA PINÓW PRZY REWIZJI HARDWARE)
 *
 *  UWAGA: Po zmianie pinów w nowej rewizji PCB zaktualizuj poniższe #define
 *  w OBU plikach firmware:
 *    1) arduino/pod_master/pod_master.ino  (SEKCJA 1, linie 36-46)
 *    2) arduino/pod_slave/pod_slave.ino    (SEKCJA 1, linie 37-47)
 *
 *  Wskazówka PCB v1.1: GPIO9 jest pinem strapping (BOOT) w ESP32-C3 —
 *  zalecane przeniesienie PIN_LED_G na wolny pin (np. GPIO6), a opcjonalnie
 *  PIN_NRF_CSN (GPIO8) i PIN_NRF_SCK (GPIO2) na GPIO0 / GPIO1.
 * =========================================================================== */
#define PIN_NRF_MISO  3   // SPI MISO → NRF24L01
#define PIN_NRF_MOSI  4   // SPI MOSI → NRF24L01
#define PIN_NRF_SCK   2   // SPI Clock → NRF24L01
#define PIN_NRF_CSN   8   // SPI Chip Select → NRF24L01
#define PIN_NRF_CE    7   // Chip Enable → NRF24L01

#define PIN_LED_R     5   // LED Czerwona  (HIGH = włączona)
#define PIN_LED_G     9   // LED Zielona   (HIGH = włączona)
#define PIN_LED_B     10  // LED Niebieska (HIGH = włączona)

#define PIN_SWITCH    20  // Przycisk — aktywny LOW (programowy debounce 30 ms)

/* ===========================================================================
 *  SEKCJA 2: KONFIGURACJA NRF24L01 I DEBOUNCE
 * =========================================================================== */
#define NRF_CHANNEL   108
#define DEBOUNCE_MS   30

const uint8_t ADDR_FROM_MASTER[5] = {0xF0, 0xF0, 0xF0, 0xF0, 0xA1};
const uint8_t ADDR_TO_MASTER[5]   = {0xF0, 0xF0, 0xF0, 0xF0, 0xB1};

RF24 radio(PIN_NRF_CE, PIN_NRF_CSN);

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
};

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

  radio.stopListening();

  // 3x retransmisja z tym samym seqId (Master deduplikuje po seqId)
  // Losowy jitter (200-500 us) ogranicza kolizje między wieloma Slave'ami
  for (uint8_t i = 0; i < 3; i++) {
    radio.write(&pkt, sizeof(SlavePacket));
    delayMicroseconds(200 + (esp_random() % 300));
  }

  radio.startListening();
  Serial.printf("[TX] SEQ=%u EVT=%u RT=%ums\n", seqId, eventId, reactionTime);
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
  radio.setPALevel(RF24_PA_MAX);
  radio.setDataRate(RF24_1MBPS);
  radio.setAutoAck(false);
  radio.enableDynamicPayloads();
  radio.openWritingPipe(ADDR_TO_MASTER);
  radio.openReadingPipe(1, ADDR_FROM_MASTER);
  radio.startListening();

  setLed(0x02);
  delay(250);
  setLed(0x00);
  Serial.printf("[INIT] Slave ID=%d gotowy (kanał=%d)\n", SLAVE_ID, NRF_CHANNEL);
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

  // ═══ KROK 2: Odbiór pakietów NRF24 (z deduplikacją seqId) ═══
  while (radio.available()) {
    uint8_t payloadSize = radio.getDynamicPayloadSize();
    if (payloadSize != sizeof(MasterPacket)) {
      radio.flush_rx();
      break;
    }

    MasterPacket pkt;
    radio.read(&pkt, sizeof(MasterPacket));

    // Ignoruj pakiety dla innych podów (bez przerywania pętli loop!)
    if (pkt.targetId != 0 && pkt.targetId != SLAVE_ID) {
      continue;
    }

    // Deduplikacja powtórzonych transmisji Mastera
    if (pkt.seqId != 0 && pkt.seqId == lastCmdSeqId) {
      continue;
    }
    lastCmdSeqId = pkt.seqId;

    Serial.printf("[RX] SEQ=%u CMD=%u TARGET=%u COL=0x%02X T=%ums\n",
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
