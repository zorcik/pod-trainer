/*******************************************************************************
 * PodTrainer - SLAVE Firmware (pod_slave.ino)
 * Target: ESP32-C3 (Arduino Core 2.x / 3.x)
 * Wersja: 3.0 (ESP-NOW — bez zewnętrznego modułu NRF24L01)
 *
 * Urządzenie podrzędne systemu PodTrainer (Slave, ID: 2-16):
 * - Komunikacja przez wbudowane radio ESP32-C3 (ESP-NOW broadcast + seqId)
 * - Zero zewnętrznych bibliotek i zero parowania adresów MAC
 * - Odbiornik stale aktywny (WIFI_PS_NONE) — opóźnienie < 1 ms
 * - Deduplikacja powtarzanych komend Mastera po seqId
 * - Programowy debouncing przycisku (30 ms) + wykrywanie zbocza (anti-hold)
 * - Nieblokujące miganie PING (przerywalne przez CMD_OFF / CMD_LIGHT)
 *
 * WAŻNE: Zmień #define SLAVE_ID przed flashowaniem każdego urządzenia (2-16)!
 ******************************************************************************/

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>

/* ===========================================================================
 *  IDENTYFIKATOR SLAVE'A — ZMIEŃ PRZED KAŻDYM FLASHEM! (Zakres: 2-16)
 * =========================================================================== */
#define SLAVE_ID  2

/* ===========================================================================
 *  SEKCJA 1: DEFINICJE PINÓW (PCB v2.0 — bez zewnętrznego NRF24)
 *
 *  UWAGA: Po zmianie pinów w kolejnej rewizji PCB zaktualizuj poniższe #define
 *  w OBU plikach firmware:
 *    1) arduino/pod_master/pod_master.ino  (SEKCJA 1)
 *    2) arduino/pod_slave/pod_slave.ino    (SEKCJA 1)
 * =========================================================================== */
#define PIN_LED_R     6   // LED Czerwona  (HIGH = włączona)
#define PIN_LED_G     5   // LED Zielona   (HIGH = włączona)
#define PIN_LED_B     10  // LED Niebieska (HIGH = włączona)

#define PIN_SWITCH    20  // Przycisk — aktywny LOW (programowy debounce 30 ms)

/* ===========================================================================
 *  SEKCJA 2: KONFIGURACJA ESP-NOW I DEBOUNCE
 * =========================================================================== */
#define ESPNOW_CHANNEL   6       // Musi pasować do pod_master.ino!
#define PACKET_MAGIC     0x5054  // "PT" — filtr obcych ramek ESP-NOW
#define PKT_TYPE_MASTER  0xA1    // Master → Slave
#define PKT_TYPE_SLAVE   0xB1    // Slave  → Master
#define DEBOUNCE_MS      30

const uint8_t BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

/* ===========================================================================
 *  SEKCJA 3: STAŁE I STRUKTURY PROTOKOŁU v3.0 (identyczne z pod_master.ino)
 * =========================================================================== */
#define CMD_PING    10
#define CMD_LIGHT   11
#define CMD_OFF     12

#define EVT_HIT     21
#define EVT_MISS    22

struct __attribute__((packed)) MasterPacket {
  uint16_t magic;
  uint8_t  pktType;
  uint8_t  seqId;
  uint8_t  cmdId;
  uint8_t  targetId;
  uint8_t  color;
  uint16_t onTime;
};

struct __attribute__((packed)) SlavePacket {
  uint16_t magic;
  uint8_t  pktType;
  uint8_t  seqId;
  uint8_t  eventId;
  uint8_t  slaveId;
  uint16_t reactionTime;
};

/* ===========================================================================
 *  SEKCJA 4: STAN SLAVE'A I KOLEJKA ODBIORCZA
 * =========================================================================== */
enum SlaveState {
  STATE_IDLE,
  STATE_ACTIVE,
  STATE_PINGING
};

QueueHandle_t xQueueRxCmd     = nullptr;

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
 *  SEKCJA 5: CALLBACK ESP-NOW I FUNKCJE POMOCNICZE
 * =========================================================================== */

void handleEspNowData(const uint8_t *data, int len) {
  if (!data || len != sizeof(MasterPacket) || !xQueueRxCmd) return;

  MasterPacket pkt;
  memcpy(&pkt, data, sizeof(MasterPacket));
  if (pkt.magic != PACKET_MAGIC || pkt.pktType != PKT_TYPE_MASTER) return;

  xQueueSend(xQueueRxCmd, &pkt, 0);
}

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
static void onEspNowRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  (void)info;
  handleEspNowData(data, len);
}
#else
static void onEspNowRecv(const uint8_t *macAddr, const uint8_t *data, int len) {
  (void)macAddr;
  handleEspNowData(data, len);
}
#endif

void setLed(uint8_t colorMask) {
  digitalWrite(PIN_LED_R, (colorMask & 0x01) ? HIGH : LOW);
  digitalWrite(PIN_LED_G, (colorMask & 0x02) ? HIGH : LOW);
  digitalWrite(PIN_LED_B, (colorMask & 0x04) ? HIGH : LOW);
}

void sendResponse(uint8_t seqId, uint8_t eventId, uint16_t reactionTime) {
  SlavePacket pkt;
  pkt.magic        = PACKET_MAGIC;
  pkt.pktType      = PKT_TYPE_SLAVE;
  pkt.seqId        = seqId;
  pkt.eventId      = eventId;
  pkt.slaveId      = SLAVE_ID;
  pkt.reactionTime = reactionTime;

  // 4x retransmisja z odstępem 10–20 ms (pewne trafienie w okno RX współistnienia BLE na Masterze)
  uint8_t okCount = 0;
  for (uint8_t i = 0; i < 4; i++) {
    if (esp_now_send(BROADCAST_MAC, (const uint8_t *)&pkt, sizeof(SlavePacket)) == ESP_OK) {
      okCount++;
    }
    if (i < 3) delay(10 + (esp_random() % 10));
  }

  Serial.printf("[ESP-NOW] TX SEQ=%u EVT=%u RT=%ums (ok=%u/4)\n",
                seqId, eventId, reactionTime, okCount);
}

/* ===========================================================================
 *  SEKCJA 6: setup()
 * =========================================================================== */
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.printf("\n=== PodTrainer Slave v3.0 (ID=%d, ESP-NOW) ===\n", SLAVE_ID);

  if (SLAVE_ID < 2 || SLAVE_ID > 16) {
    Serial.println("[BŁĄD] Nieprawidłowe SLAVE_ID! Zakres: 2-16.");
    while (true) { delay(1000); }
  }

  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  pinMode(PIN_SWITCH, INPUT_PULLUP);
  setLed(0x00);

  lastRawBtn     = digitalRead(PIN_SWITCH);
  debouncedBtn   = lastRawBtn;
  lastDebounceMs = millis();
  buttonArmed    = (debouncedBtn == HIGH);

  xQueueRxCmd = xQueueCreate(16, sizeof(MasterPacket));
  if (!xQueueRxCmd) {
    Serial.println("[INIT] BŁĄD: Nie udało się utworzyć kolejki RX!");
    while (true) { delay(1000); }
  }

  // --- Inicjalizacja ESP-NOW (odbiornik bez uśpienia = błyskawiczny odbiór) ---
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, true);
  WiFi.setTxPower(WIFI_POWER_15dBm);
  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() != ESP_OK) {
    Serial.println("[INIT] BŁĄD: Inicjalizacja ESP-NOW nie powiodła się!");
    while (true) {
      setLed(0x01); delay(150);
      setLed(0x00); delay(150);
    }
  }

  esp_now_register_recv_cb(onEspNowRecv);

  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, BROADCAST_MAC, 6);
  peerInfo.channel = 0;
  peerInfo.ifidx   = WIFI_IF_STA;
  peerInfo.encrypt = false;
  if (esp_now_add_peer(&peerInfo) != ESP_OK) {
    Serial.println("[INIT] BŁĄD: Nie udało się dodać peera broadcast ESP-NOW!");
    while (true) { delay(1000); }
  }

  setLed(0x02);
  delay(250);
  setLed(0x00);
  Serial.printf("[INIT] Slave ID=%d gotowy (ESP-NOW kanał=%d, MAC=%s)\n",
                SLAVE_ID, ESPNOW_CHANNEL, WiFi.macAddress().c_str());

  // Krótki test łącza Slave → Master przy starcie (seqId=0 — Master tylko loguje)
  delay(100);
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

  // ═══ KROK 2: Odbiór komend ESP-NOW z kolejki (deduplikacja po seqId) ═══
  MasterPacket pkt;
  while (xQueueReceive(xQueueRxCmd, &pkt, 0) == pdTRUE) {
    if (pkt.targetId != 0 && pkt.targetId != SLAVE_ID) {
      continue;
    }

    if (pkt.seqId != 0 && pkt.seqId == lastCmdSeqId) {
      continue;
    }
    lastCmdSeqId = pkt.seqId;

    Serial.printf("[ESP-NOW] RX OK SEQ=%u CMD=%u TARGET=%u COL=0x%02X T=%ums\n",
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

  delay(1);
}
