/*******************************************************************************
 * PodTrainer - MASTER Firmware (pod_master.ino)
 * Target: ESP32-C3 (Arduino Core)
 * Wersja: 2.0
 *
 * Urządzenie nadrzędne systemu PodTrainer:
 * - Zarządza komunikacją BLE z aplikacją mobilną (Nordic UART Service)
 * - Kontroluje komunikację NRF24L01 z urządzeniami Slave (ID 2-16)
 * - Obsługuje deduplikację pakietów NRF24 (seqId) i bezpieczeństwo timeoutów
 * - Uruchamia silnik gry (5 trybów: Random/Decoy, Sequence, HomeBase, DuelZones, SpeedRamp)
 * - Fizycznie uczestniczy w grze jako Pod ID=1 (wirtualizacja przez kolejkę FreeRTOS)
 *
 * Architektura: FreeRTOS — 3 zadania + 4 kolejki
 ******************************************************************************/

#include <SPI.h>
#include <RF24.h>
#include <nRF24L01.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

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
 *  SEKCJA 2: KONFIGURACJA SYSTEMOWA I NRF24L01
 * =========================================================================== */
#define NRF_CHANNEL      76    // 2476 MHz — czysty kanał w paśmie anteny 2.4 GHz (z dala od BLE ch37/38/39)
#define NRF_PAYLOAD_SIZE 6     // Stały rozmiar pakietu NRF24
#define NRF_SPI_SPEED    4000000  // Stabilne 4 MHz dla SPI
#define MASTER_ID        1     // Master zawsze ma ID = 1
#define MAX_PODS         16    // Maksymalna liczba podów (ID 1..16)
#define DEBOUNCE_MS      30    // Programowy debouncing przycisku (ms)
#define SAFETY_EXTRA_MS  2000  // Dodatkowy margines safety timeoutu (ms)

// Bezpieczne opóźnienie FreeRTOS (gwarantuje min. 1 tick nawet przy 100 Hz)
#define SAFE_DELAY_MS(ms) vTaskDelay((pdMS_TO_TICKS(ms) > 0) ? pdMS_TO_TICKS(ms) : 1)

// Adresy 5-bajtowe (wspólna baza 4 B + unikalny bajt 0 dla każdego urządzenia):
//   Master RX:  { 0x01, 0x35, 0xF0, 0xD3, 0xE7 }
//   Slave ID N: { 0x10 + N, 0x35, 0xF0, 0xD3, 0xE7 } (N = 2..16)
const uint8_t ADDR_TO_MASTER[5] = {0x01, 0x35, 0xF0, 0xD3, 0xE7};

RF24 radio(PIN_NRF_CE, PIN_NRF_CSN, NRF_SPI_SPEED);

/* ===========================================================================
 *  SEKCJA 3: UUID-y BLE (Nordic UART Service — NUS)
 * =========================================================================== */
#define SERVICE_UUID   "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define RX_UUID        "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"  // App → Master (Write)
#define TX_UUID        "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"  // Master → App (Notify)

BLEServer         *pServer           = nullptr;
BLECharacteristic *pTxCharacteristic = nullptr;
volatile bool      bleConnected      = false;
volatile bool      bleNeedRestartAdv = false;

/* ===========================================================================
 *  SEKCJA 4: STAŁE PROTOKOŁU v2.0
 * =========================================================================== */

// Komendy Master → Slave (NRF24)
#define CMD_PING    10   // Identyfikacja — pod miga białym 3 razy
#define CMD_LIGHT   11   // Zapal LED — rozpocznij pomiar reakcji
#define CMD_OFF     12   // Zgaś LED natychmiast

// Zdarzenia Slave → Master (NRF24)
#define EVT_HIT     21   // Trafienie — przycisk wciśnięty w czasie
#define EVT_MISS    22   // Pudło — upłynął timeout bez reakcji

// Typy notyfikacji BLE (Master → App, 9 bajtów)
#define BLE_GAME_OVER  0x20  // Koniec gry (playerId = zwycięzca 0/1/2)
#define BLE_HIT        0x21  // Trafienie + czas reakcji + aktualne wyniki
#define BLE_MISS       0x22  // Pudło + aktualne wyniki
#define BLE_ROUND_OK   0x23  // Ukończona runda (np. Simon Says)
#define BLE_FOUL       0x24  // Uderzenie pułapki (tryb Go/No-Go)

// Komendy BLE (App → Master, bajt 0 Game Schema)
#define BLE_CMD_PING     0x10  // Ping/Identyfikacja podów
#define BLE_CMD_START    0x11  // Start gry z pełnym 16-bajtowym schematem
#define BLE_CMD_STOP     0x12  // Natychmiastowe zatrzymanie gry
#define BLE_CMD_TEST_LED 0x13  // Test koloru LED: mode=podId (0=wszystkie, 1-16), colors=0..7, timeout=ms

// Tryby gry (bajt MODE)
#define MODE_RANDOM      1   // Random Strike / Iron Man / Go-No-Go / Gorączka Duo
#define MODE_SEQUENCE    2   // Simon Says (pamięć sekwencji)
#define MODE_HOME_BASE   3   // Baza Sprint (naprzemiennie: cel ↔ baza Pod #1)
#define MODE_DUEL_ZONES  4   // Strefa 1v1 (połowa podów dla G1, połowa dla G2)
#define MODE_SPEED_RAMP  5   // Turbo Przetrwanie (coraz szybciej, N żyć)
#define MODE_COLOR_PARTY 6   // Wyścig Kolorów (2–6 graczy, każdy ma własny kolor)

#define MAX_PARTY_PLAYERS 6
// Paleta 6 wyraźnych kolorów dla graczy 1..6: Czerwony, Zielony, Niebieski, Żółty, Magenta, Cyjan
const uint8_t PARTY_COLORS[MAX_PARTY_PLAYERS] = { 0x01, 0x02, 0x04, 0x03, 0x05, 0x06 };

// Flagi modyfikatorów gry (bajt FLAGS)
#define FLAG_MISS_PENALTY  0x01  // Bit 0: MISS odejmuje 1 pkt
#define FLAG_MULTI_LIGHT   0x04  // Bit 2: Wiele podów świeci jednocześnie
#define FLAG_NO_REPEAT     0x08  // Bit 3: Nie losuj tego samego poda 2x pod rząd
#define FLAG_DECOY         0x10  // Bit 4: Pułapka (górny nibble COLORS = kolor zakazany)
#define FLAG_MULTIPLAYER   0x20  // Bit 5: Tryb 2 graczy (dolny=P1, górny=P2)

/* ===========================================================================
 *  SEKCJA 5: STRUKTURY DANYCH (packed) — PROTOKÓŁ v2.0
 * =========================================================================== */

/**
 * Pakiet Master → Slave przez NRF24 (6 bajtów).
 * Pole seqId (1..255) służy do deduplikacji powtarzanych transmisji.
 */
struct __attribute__((packed)) MasterPacket {
  uint8_t  seqId;
  uint8_t  cmdId;
  uint8_t  targetId;
  uint8_t  color;
  uint16_t onTime;
};

/**
 * Pakiet Slave → Master przez NRF24 (stałe 6 bajtów, wyrównane do MasterPacket).
 * Pole seqId jest echem seqId z komendy CMD_LIGHT, która zapaliła pod.
 */
struct __attribute__((packed)) SlavePacket {
  uint8_t  seqId;
  uint8_t  eventId;
  uint8_t  slaveId;
  uint16_t reactionTime;
  uint8_t  reserved;
};

static_assert(sizeof(MasterPacket) == NRF_PAYLOAD_SIZE, "MasterPacket musi mieć 6 bajtów");
static_assert(sizeof(SlavePacket)  == NRF_PAYLOAD_SIZE, "SlavePacket musi mieć 6 bajtów");

/**
 * Schemat Gry — 16-bajtowa struktura otrzymywana z aplikacji przez BLE (LE).
 */
struct __attribute__((packed)) GameSchema {
  uint8_t  cmdId;      // Bajt 0:     0x10=Ping, 0x11=Start, 0x12=Stop
  uint8_t  mode;       // Bajt 1:     1..5
  uint16_t pods;       // Bajty 2-3:  Maska aktywnych podów (bit0=ID1..bit15=ID16)
  uint16_t timeLim;    // Bajty 4-5:  Limit czasu gry w sekundach (0=brak)
  uint16_t scoreLim;   // Bajty 6-7:  Limit punktów lub liczba żyć w SpeedRamp (0=brak)
  uint16_t timeout;    // Bajty 8-9:  Czas świecenia poda w ms
  uint16_t delMin;     // Bajty 10-11: Min. odstęp między zapaleniami w ms
  uint16_t delMax;     // Bajty 12-13: Max. odstęp między zapaleniami w ms
  uint8_t  colors;     // Bajt 14:    Dolny nibble=Kolor1/P1, górny=Kolor2/P2/Decoy/Base
  uint8_t  flags;      // Bajt 15:    Flagi modyfikatorów gry
};

/* ===========================================================================
 *  SEKCJA 6: STAN SILNIKA GRY
 * =========================================================================== */

enum GameState { STATE_IDLE, STATE_RUNNING, STATE_GAME_OVER };
volatile GameState gameState = STATE_IDLE;

// Zdekodowane parametry bieżącej gry
uint8_t  gameMode      = 0;
uint16_t gamePodsMask  = 0;
uint16_t gameTimeLim   = 0;     // sekundy
uint16_t gameScoreLim  = 0;     // punkty lub życia (SpeedRamp)
uint16_t gameTimeout   = 0;     // ms
uint16_t gameDelMin    = 0;     // ms
uint16_t gameDelMax    = 0;     // ms
uint8_t  gameColors    = 0;
uint8_t  gameFlags     = 0;

// Lista aktywnych podów (posortowana rosnąco z maski bitowej)
uint8_t  activePods[MAX_PODS];
uint8_t  numActivePods = 0;

// Wyniki i statystyki
int16_t  score1        = 0;     // Gracz 1 / wynik singleplayer
int16_t  score2        = 0;     // Gracz 2 / pozostałe życia w SpeedRamp
int16_t  partyScores[MAX_PARTY_PLAYERS + 1] = {0}; // Wyniki graczy 1..6 (MODE_COLOR_PARTY)
uint8_t  partyPlayerCount = 0;
uint16_t totalHits     = 0;
uint16_t totalMisses   = 0;

// Stan każdego poda (indeksowane 1..16) — deduplikacja i safety timeouty
bool          podIsLit[MAX_PODS + 1]          = {false};
uint8_t       podExpectedSeq[MAX_PODS + 1]    = {0};
uint8_t       podAssignedColor[MAX_PODS + 1]  = {0};
uint8_t       podAssignedPlayer[MAX_PODS + 1] = {0};
bool          podIsDecoy[MAX_PODS + 1]        = {false};
unsigned long podLitTimeMs[MAX_PODS + 1]      = {0};

// Generator numerów sekwencyjnych komend (1..255, 0 omijane)
uint8_t nextMasterSeq = 1;

/* ===========================================================================
 *  SEKCJA 7: UCHWYTY FreeRTOS (kolejki i zadania)
 * =========================================================================== */
QueueHandle_t xQueueBleRx      = nullptr;
QueueHandle_t xQueueNrfTx      = nullptr;
QueueHandle_t xQueueGameEvents = nullptr;
QueueHandle_t xQueueLocalCmd   = nullptr;

TaskHandle_t hTaskNrf          = nullptr;
TaskHandle_t hTaskLocalPod     = nullptr;
TaskHandle_t hTaskGameEngine   = nullptr;

/* ===========================================================================
 *  SEKCJA 8: FUNKCJE POMOCNICZE
 * =========================================================================== */

void makeSlaveAddr(uint8_t slaveId, uint8_t outAddr[5]) {
  outAddr[0] = (uint8_t)(0x10 + slaveId);
  outAddr[1] = 0x35;
  outAddr[2] = 0xF0;
  outAddr[3] = 0xD3;
  outAddr[4] = 0xE7;
}

uint32_t hwRandom(uint32_t minVal, uint32_t maxVal) {
  if (minVal >= maxVal) return minVal;
  return minVal + (esp_random() % (maxVal - minVal + 1));
}

uint8_t allocateSeqId() {
  uint8_t seq = nextMasterSeq++;
  if (nextMasterSeq == 0) nextMasterSeq = 1;
  return seq;
}

void setLed(uint8_t colorMask) {
  digitalWrite(PIN_LED_R, (colorMask & 0x01) ? HIGH : LOW);
  digitalWrite(PIN_LED_G, (colorMask & 0x02) ? HIGH : LOW);
  digitalWrite(PIN_LED_B, (colorMask & 0x04) ? HIGH : LOW);
}

void decodePodsMask(uint16_t mask) {
  numActivePods = 0;
  for (uint8_t i = 0; i < MAX_PODS; i++) {
    if (mask & (1U << i)) {
      activePods[numActivePods++] = i + 1;
    }
  }
}

bool isMultiplayerGame() {
  return (gameFlags & FLAG_MULTIPLAYER) != 0;
}

uint8_t getColor1(uint8_t colors) {
  uint8_t c = colors & 0x07;
  return (c == 0) ? 0x01 : c;
}

uint8_t getColor2(uint8_t colors) {
  uint8_t c = (colors >> 4) & 0x07;
  return (c == 0) ? 0x04 : c;
}

uint8_t pickRandomPod(uint8_t excludePod = 0) {
  if (numActivePods == 0) return 0;
  if (numActivePods == 1 || excludePod == 0) {
    return activePods[hwRandom(0, numActivePods - 1)];
  }
  uint8_t candidates[MAX_PODS];
  uint8_t count = 0;
  for (uint8_t i = 0; i < numActivePods; i++) {
    if (activePods[i] != excludePod) {
      candidates[count++] = activePods[i];
    }
  }
  if (count == 0) return activePods[0];
  return candidates[hwRandom(0, count - 1)];
}

void resetPodTracking() {
  memset(podIsLit, 0, sizeof(podIsLit));
  memset(podExpectedSeq, 0, sizeof(podExpectedSeq));
  memset(podAssignedColor, 0, sizeof(podAssignedColor));
  memset(podAssignedPlayer, 0, sizeof(podAssignedPlayer));
  memset(podIsDecoy, 0, sizeof(podIsDecoy));
  memset(podLitTimeMs, 0, sizeof(podLitTimeMs));
}

/**
 * Wyślij surowy pakiet komendy do poda (Master ID=1 przez kolejkę lokalną,
 * Slave ID=2..16 lub broadcast ID=0 przez kolejkę NRF24).
 */
void sendPacketToPod(uint8_t targetId, uint8_t cmdId, uint8_t color, uint16_t onTime, uint8_t seqId) {
  MasterPacket pkt;
  pkt.seqId    = seqId;
  pkt.cmdId    = cmdId;
  pkt.targetId = targetId;
  pkt.color    = color;
  pkt.onTime   = onTime;

  if (targetId == MASTER_ID) {
    xQueueSend(xQueueLocalCmd, &pkt, pdMS_TO_TICKS(50));
  } else {
    xQueueSend(xQueueNrfTx, &pkt, pdMS_TO_TICKS(50));
  }
}

/**
 * Zapal konkretny pod i zarejestruj oczekiwany seqId oraz timestamp (do deduplikacji i safety timeoutu).
 */
void lightPod(uint8_t podId, uint8_t color, uint16_t onTime, bool isDecoy = false) {
  if (podId < 1 || podId > MAX_PODS) return;

  uint8_t seq = allocateSeqId();
  podIsLit[podId]         = true;
  podExpectedSeq[podId]   = seq;
  podAssignedColor[podId] = color;
  podIsDecoy[podId]       = isDecoy;
  podLitTimeMs[podId]     = millis();

  sendPacketToPod(podId, CMD_LIGHT, color, onTime, seq);
}

/**
 * Zweryfikuj przychodzące zdarzenie od poda (ochrona przed duplikatami NRF24 i śmieciami).
 * Zwraca true wyłącznie dla pierwszego, poprawnego pakietu pasującego do aktywnego seqId.
 */
bool acceptPodEvent(const SlavePacket &evt) {
  if (evt.slaveId < 1 || evt.slaveId > MAX_PODS) return false;
  if (!podIsLit[evt.slaveId]) return false;
  if (evt.seqId != podExpectedSeq[evt.slaveId]) return false;

  podIsLit[evt.slaveId]       = false;
  podExpectedSeq[evt.slaveId] = 0;
  return true;
}

/**
 * Bezwarunkowo wyłącz wszystkie aktywne pody (unicast z AutoAck + lokalny pod Mastera).
 */
void allPodsOff() {
  resetPodTracking();
  uint8_t seq = allocateSeqId();
  sendPacketToPod(MASTER_ID, CMD_OFF, 0, 0, seq);

  if (numActivePods > 0) {
    for (uint8_t i = 0; i < numActivePods; i++) {
      if (activePods[i] != MASTER_ID) {
        sendPacketToPod(activePods[i], CMD_OFF, 0, 0, allocateSeqId());
      }
    }
  } else {
    for (uint8_t id = 2; id <= 10; id++) {
      sendPacketToPod(id, CMD_OFF, 0, 0, allocateSeqId());
    }
  }
}

void flushEventQueue() {
  SlavePacket evt;
  while (xQueueReceive(xQueueGameEvents, &evt, 0) == pdTRUE) {
    // Odrzuć zaległe zdarzenia
  }
}

/**
 * Wyślij 9-bajtową notyfikację BLE v2.0 do aplikacji:
 *   [0]     EVENT_ID   (0x20..0x24)
 *   [1]     POD_ID     (1..16 lub 0)
 *   [2..3]  VALUE      (uint16_t BE: czas reakcji w ms / numer rundy)
 *   [4]     PLAYER_ID  (0=single, 1=P1, 2=P2; przy GAME_OVER: zwycięzca 0/1/2)
 *   [5..6]  SCORE_1    (int16_t BE)
 *   [7..8]  SCORE_2    (int16_t BE)
 */
void sendBleNotifyRaw(uint8_t eventId, uint8_t podId, uint16_t value, uint8_t playerId, int16_t s1Val, int16_t s2Val) {
  if (!bleConnected || !pTxCharacteristic) return;

  uint16_t s1 = (uint16_t)s1Val;
  uint16_t s2 = (uint16_t)s2Val;

  uint8_t data[9];
  data[0] = eventId;
  data[1] = podId;
  data[2] = (value >> 8) & 0xFF;
  data[3] = value & 0xFF;
  data[4] = playerId;
  data[5] = (s1 >> 8) & 0xFF;
  data[6] = s1 & 0xFF;
  data[7] = (s2 >> 8) & 0xFF;
  data[8] = s2 & 0xFF;

  pTxCharacteristic->setValue(data, sizeof(data));
  pTxCharacteristic->notify();
}

void sendBleNotify(uint8_t eventId, uint8_t podId, uint16_t value, uint8_t playerId) {
  sendBleNotifyRaw(eventId, podId, value, playerId, score1, score2);
}

void sendGameOverNotify() {
  if (gameMode == MODE_COLOR_PARTY && partyPlayerCount >= 2) {
    int16_t bestScore = -32768;
    uint8_t winner    = 0;
    uint8_t tieCount  = 0;
    for (uint8_t p = 1; p <= partyPlayerCount; p++) {
      if (partyScores[p] > bestScore) {
        bestScore = partyScores[p];
        winner    = p;
        tieCount  = 1;
      } else if (partyScores[p] == bestScore) {
        tieCount++;
      }
    }
    if (tieCount > 1) winner = 0;  // Remis na 1. miejscu
    sendBleNotifyRaw(BLE_GAME_OVER, 0, 0, winner, bestScore, (int16_t)totalHits);
    return;
  }

  uint8_t winner = 0;
  if (isMultiplayerGame()) {
    if (score1 > score2) winner = 1;
    else if (score2 > score1) winner = 2;
  }
  sendBleNotify(BLE_GAME_OVER, 0, 0, winner);
}

/* ===========================================================================
 *  SEKCJA 9: CALLBACKI BLE
 * =========================================================================== */

class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *pSrv) override {
    bleConnected = true;
    bleNeedRestartAdv = false;
    Serial.println("[BLE] Klient połączony");
  }

  void onDisconnect(BLEServer *pSrv) override {
    bleConnected = false;
    bleNeedRestartAdv = true;  // Advertising wznowi bezpiecznie pętla loop()
    Serial.println("[BLE] Klient rozłączony");
  }
};

class RxCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pCharacteristic) override {
    uint8_t *data = pCharacteristic->getData();
    size_t   len  = pCharacteristic->getLength();

    if (len < 1 || !data) return;
    Serial.printf("[BLE] RX %u B, CMD=0x%02X\n", (unsigned)len, data[0]);

    GameSchema schema;
    memset(&schema, 0, sizeof(schema));
    size_t copyLen = (len >= sizeof(GameSchema)) ? sizeof(GameSchema) : len;
    memcpy(&schema, data, copyLen);

    xQueueSend(xQueueBleRx, &schema, 0);
  }
};

/* ===========================================================================
 *  SEKCJA 10: ZADANIE FreeRTOS — HANDLER RADIOWY NRF24
 * =========================================================================== */
void taskNrf(void *param) {
  Serial.println("[NRF] Zadanie radiowe uruchomione");

  while (true) {
    // --- TX: wyślij wszystkie oczekujące pakiety (Unicast z sprzętowym AutoAck!) ---
    MasterPacket txPkt;
    while (xQueueReceive(xQueueNrfTx, &txPkt, 0) == pdTRUE) {
      if (txPkt.targetId < 2 || txPkt.targetId > MAX_PODS) continue;

      uint8_t targetAddr[5];
      makeSlaveAddr(txPkt.targetId, targetAddr);

      radio.stopListening();
      radio.openWritingPipe(targetAddr);

      // Sprzętowe Enhanced ShockBurst (10 prób w chipie) + 1 ponowienie po 2ms w razie kolizji z BLE
      unsigned long t0 = millis();
      bool ack = radio.write(&txPkt, NRF_PAYLOAD_SIZE);
      if (!ack) {
        delayMicroseconds(2000);
        ack = radio.write(&txPkt, NRF_PAYLOAD_SIZE);
      }
      unsigned long dt = millis() - t0;

      radio.startListening();

      Serial.printf("[NRF] TX → ID:%u CMD:%u SEQ:%u COL:0x%02X T:%ums (ack=%s, dt=%lums, chip=%d)\n",
                    txPkt.targetId, txPkt.cmdId, txPkt.seqId, txPkt.color, txPkt.onTime,
                    ack ? "OK" : "BRAK", dt, radio.isChipConnected() ? 1 : 0);
    }

    // --- RX: odczytaj wszystkie dostępne pakiety z FIFO NRF24 (stały rozmiar 6 B) ---
    while (radio.available()) {
      SlavePacket rxPkt;
      radio.read(&rxPkt, NRF_PAYLOAD_SIZE);

      Serial.printf("[NRF] RX ← ID:%u EVT:%u SEQ:%u RT:%ums\n",
                    rxPkt.slaveId, rxPkt.eventId, rxPkt.seqId, rxPkt.reactionTime);

      if (rxPkt.slaveId >= 2 && rxPkt.slaveId <= MAX_PODS && rxPkt.seqId != 0) {
        xQueueSend(xQueueGameEvents, &rxPkt, 0);
      }
    }

    SAFE_DELAY_MS(1);
  }
}

/* ===========================================================================
 *  SEKCJA 11: ZADANIE FreeRTOS — LOKALNY POD MASTERA (ID=1)
 *
 *  Programowy debouncing (30 ms) + wykrywanie zbocza opadającego (anti-hold),
 *  identyczne zachowanie jak na Slave.
 * =========================================================================== */
void taskLocalPod(void *param) {
  Serial.println("[LOCAL] Handler poda Mastera (ID=1) uruchomiony");

  enum LocalState { LOCAL_IDLE, LOCAL_ACTIVE, LOCAL_PINGING };
  LocalState    state           = LOCAL_IDLE;
  unsigned long lightStartMs    = 0;
  uint16_t      currentOnTime   = 0;
  uint8_t       activeSeqId     = 0;

  // Stan nieblokującego migania PING
  uint8_t       pingStep        = 0;
  unsigned long pingLastMs      = 0;

  // Programowy debounce + detekcja zbocza
  int           lastRawBtn      = digitalRead(PIN_SWITCH);
  int           debouncedBtn    = lastRawBtn;
  unsigned long lastDebounceMs  = millis();
  bool          buttonArmed     = (debouncedBtn == HIGH);

  while (true) {
    unsigned long now = millis();

    // --- Odczyt i programowy debounce przycisku ---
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
          buttonArmed = true;  // Przycisk puszczony — uzbrój dla kolejnego wciśnięcia
        } else if (debouncedBtn == LOW && buttonArmed) {
          fellToLow = true;
          buttonArmed = false;
        }
      }
    }

    // --- Odbiór komend z silnika gry ---
    MasterPacket pkt;
    TickType_t waitTicks = (pdMS_TO_TICKS(1) > 0) ? pdMS_TO_TICKS(1) : 1;
    if (xQueueReceive(xQueueLocalCmd, &pkt, waitTicks) == pdTRUE) {
      switch (pkt.cmdId) {
        case CMD_PING:
          state      = LOCAL_PINGING;
          pingStep   = 0;
          pingLastMs = now;
          setLed(0x07);
          break;

        case CMD_LIGHT:
          setLed(pkt.color);
          lightStartMs  = millis();
          currentOnTime = pkt.onTime;
          activeSeqId   = pkt.seqId;
          state         = LOCAL_ACTIVE;
          // Anti-hold: jeśli przycisk jest trzymany przy zapaleniu, wymagaj puszczenia
          buttonArmed   = (debouncedBtn == HIGH);
          fellToLow     = false;
          break;

        case CMD_OFF:
          setLed(0x00);
          state = LOCAL_IDLE;
          break;
      }
    }

    // --- Obsługa stanów lokalnego poda ---
    if (state == LOCAL_PINGING) {
      if ((millis() - pingLastMs) >= 200) {
        pingLastMs = millis();
        pingStep++;
        if (pingStep >= 6) {
          setLed(0x00);
          state = LOCAL_IDLE;
        } else {
          setLed((pingStep % 2 == 0) ? 0x07 : 0x00);
        }
      }
    } else if (state == LOCAL_ACTIVE) {
      if (fellToLow) {
        uint16_t reaction = (uint16_t)(millis() - lightStartMs);
        setLed(0x00);
        state = LOCAL_IDLE;

        SlavePacket evt;
        evt.seqId        = activeSeqId;
        evt.eventId      = EVT_HIT;
        evt.slaveId      = MASTER_ID;
        evt.reactionTime = reaction;
        evt.reserved     = 0;
        xQueueSend(xQueueGameEvents, &evt, pdMS_TO_TICKS(10));
      } else if (currentOnTime > 0 && (millis() - lightStartMs) >= currentOnTime) {
        setLed(0x00);
        state = LOCAL_IDLE;

        SlavePacket evt;
        evt.seqId        = activeSeqId;
        evt.eventId      = EVT_MISS;
        evt.slaveId      = MASTER_ID;
        evt.reactionTime = currentOnTime;
        evt.reserved     = 0;
        xQueueSend(xQueueGameEvents, &evt, pdMS_TO_TICKS(10));
      }
    }
  }
}

/* ===========================================================================
 *  SEKCJA 12: SILNIK GRY — FUNKCJE WSPÓLNE I 5 TRYBÓW GRY
 * =========================================================================== */

bool checkStopRequest() {
  // Zatrzymaj grę natychmiast, jeśli klient BLE się rozłączył
  if (!bleConnected) {
    Serial.println("[GRA] Przerwano — utracono połączenie BLE");
    return true;
  }

  GameSchema cmd;
  if (xQueueReceive(xQueueBleRx, &cmd, 0) == pdTRUE) {
    if (cmd.cmdId == BLE_CMD_STOP) {
      Serial.println("[GRA] Otrzymano komendę STOP");
      return true;
    }
  }
  return false;
}

bool checkGameLimits(unsigned long gameStartMs) {
  if (gameTimeLim > 0) {
    if ((millis() - gameStartMs) >= ((unsigned long)gameTimeLim * 1000UL)) {
      return true;
    }
  }
  if (gameScoreLim > 0 && gameMode != MODE_SPEED_RAMP) {
    if (score1 >= (int16_t)gameScoreLim) return true;
    if (isMultiplayerGame() && score2 >= (int16_t)gameScoreLim) return true;
  }
  return false;
}

/* ---------------------------------------------------------------------------
 *  TRYB 1: RANDOM STRIKE / IRON MAN / GO-NO-GO (PUŁAPKA) / GORĄCZKA DUO
 * --------------------------------------------------------------------------- */
void runRandomStrike() {
  Serial.println("[GRA] Tryb: Random Strike");
  unsigned long gameStartMs = millis();

  bool multiLight   = (gameFlags & FLAG_MULTI_LIGHT) != 0;
  bool penalizeMiss = (gameFlags & FLAG_MISS_PENALTY) != 0;
  bool noRepeat     = (gameFlags & FLAG_NO_REPEAT) != 0;
  bool decoyMode    = (gameFlags & FLAG_DECOY) != 0;
  bool mp           = isMultiplayerGame();

  uint8_t c1 = getColor1(gameColors);
  uint8_t c2 = getColor2(gameColors);

  bool          waitingForEvent = false;
  uint8_t       lastLitPod      = 0;
  unsigned long delayStartMs    = millis();
  unsigned long delayTargetMs   = hwRandom(gameDelMin, gameDelMax);

  while (true) {
    if (checkStopRequest()) break;
    if (checkGameLimits(gameStartMs)) break;

    // --- Przetwórz zdarzenia z deduplikacją ---
    SlavePacket evt;
    while (xQueueReceive(xQueueGameEvents, &evt, 0) == pdTRUE) {
      if (!acceptPodEvent(evt)) continue;

      uint8_t hitColor = podAssignedColor[evt.slaveId];
      bool    wasDecoy = podIsDecoy[evt.slaveId];
      uint8_t playerId = 0;

      if (mp) {
        playerId = (hitColor == c1) ? 1 : 2;
      }

      if (evt.eventId == EVT_HIT) {
        if (decoyMode && wasDecoy) {
          // Trafiono pułapkę (zakazany kolor) — kara -2 pkt
          totalMisses++;
          score1 -= 2;
          sendBleNotify(BLE_FOUL, evt.slaveId, evt.reactionTime, 0);
        } else {
          totalHits++;
          if (mp) {
            if (playerId == 1) score1++; else score2++;
          } else {
            score1++;
          }
          sendBleNotify(BLE_HIT, evt.slaveId, evt.reactionTime, playerId);
        }
      } else if (evt.eventId == EVT_MISS) {
        if (decoyMode && wasDecoy) {
          // Pułapka poprawnie zignorowana — brak kary i brak liczenia jako MISS
        } else {
          totalMisses++;
          if (penalizeMiss) {
            if (mp) {
              if (playerId == 1) score1--; else score2--;
            } else {
              score1--;
            }
          }
          sendBleNotify(BLE_MISS, evt.slaveId, 0, playerId);
        }
      }

      if (!multiLight) {
        waitingForEvent = false;
        delayStartMs    = millis();
        delayTargetMs   = hwRandom(gameDelMin, gameDelMax);
      }

      if (checkGameLimits(gameStartMs)) return;
    }

    // --- Safety timeout dla KAŻDEGO zapalonego poda (także w multi-light!) ---
    if (gameTimeout > 0) {
      unsigned long now = millis();
      unsigned long safetyLimit = (unsigned long)gameTimeout + SAFETY_EXTRA_MS;
      for (uint8_t i = 0; i < numActivePods; i++) {
        uint8_t pid = activePods[i];
        if (podIsLit[pid] && (now - podLitTimeMs[pid]) >= safetyLimit) {
          podIsLit[pid]       = false;
          podExpectedSeq[pid] = 0;

          if (!(decoyMode && podIsDecoy[pid])) {
            uint8_t playerId = mp ? ((podAssignedColor[pid] == c1) ? 1 : 2) : 0;
            totalMisses++;
            if (penalizeMiss) {
              if (mp) {
                if (playerId == 1) score1--; else score2--;
              } else {
                score1--;
              }
            }
            sendBleNotify(BLE_MISS, pid, 0, playerId);
          }

          if (!multiLight) {
            waitingForEvent = false;
            delayStartMs    = millis();
            delayTargetMs   = hwRandom(gameDelMin, gameDelMax);
          }
          Serial.printf("[GRA] Safety timeout poda %u\n", pid);
        }
      }
    }

    // --- Zapal kolejny pod ---
    bool canLight = multiLight ? true : !waitingForEvent;
    if (canLight && (millis() - delayStartMs) >= delayTargetMs) {
      uint8_t pod = 0;

      if (multiLight) {
        uint8_t unlit[MAX_PODS];
        uint8_t numUnlit = 0;
        for (uint8_t i = 0; i < numActivePods; i++) {
          if (!podIsLit[activePods[i]]) {
            unlit[numUnlit++] = activePods[i];
          }
        }
        if (numUnlit > 0) {
          pod = unlit[hwRandom(0, numUnlit - 1)];
        }
      } else {
        pod = pickRandomPod(noRepeat ? lastLitPod : 0);
      }

      if (pod > 0) {
        uint8_t color   = c1;
        bool    isDecoy = false;

        if (mp) {
          color = (hwRandom(0, 1) == 0) ? c1 : c2;
        } else if (decoyMode) {
          // ~30% szans na kolor pułapki
          if (hwRandom(0, 9) < 3) {
            color   = c2;
            isDecoy = true;
          }
        }

        lightPod(pod, color, gameTimeout, isDecoy);
        lastLitPod = pod;

        if (!multiLight) {
          waitingForEvent = true;
        }

        delayStartMs  = millis();
        delayTargetMs = hwRandom(gameDelMin, gameDelMax);
      }
    }

    SAFE_DELAY_MS(5);
  }
}

/* ---------------------------------------------------------------------------
 *  TRYB 2: SEQUENCE (Simon Says / Pamięć Absolutna)
 *
 *  Naprawione:
 *  - deduplikacja przez seqId (brak potrójnych eventów)
 *  - flushEventQueue() między fazą pokazu a fazą odtwarzania
 *  - nieblokujące ponowne zapalanie trafionego poda (powtórzenia w sekwencji działają!)
 * --------------------------------------------------------------------------- */
void runSequence() {
  Serial.println("[GRA] Tryb: Sequence (Simon Says)");
  if (numActivePods < 2) return;

  uint8_t sequence[128];
  uint8_t seqLen    = 0;
  uint8_t gameColor = getColor1(gameColors);
  uint16_t showTime = (gameTimeout >= 300) ? gameTimeout : 1200;
  uint16_t showGap  = (gameDelMin >= 100) ? gameDelMin : 400;

  while (true) {
    if (checkStopRequest()) break;

    sequence[seqLen++] = pickRandomPod();
    Serial.printf("[GRA] Simon Says — runda %u\n", seqLen);

    // ═══ FAZA 1: POKAZ SEKWENCJI ═══
    allPodsOff();
    SAFE_DELAY_MS(500);
    flushEventQueue();

    for (uint8_t i = 0; i < seqLen; i++) {
      if (checkStopRequest()) return;

      lightPod(sequence[i], gameColor, showTime);

      bool resolved = false;
      unsigned long showStart = millis();
      while (!resolved) {
        if (checkStopRequest()) return;

        SlavePacket evt;
        if (xQueueReceive(xQueueGameEvents, &evt, pdMS_TO_TICKS(10)) == pdTRUE) {
          if (acceptPodEvent(evt) && evt.slaveId == sequence[i]) {
            resolved = true;
          }
        }
        if ((millis() - showStart) >= (unsigned long)showTime + SAFETY_EXTRA_MS) {
          podIsLit[sequence[i]]       = false;
          podExpectedSeq[sequence[i]] = 0;
          resolved = true;
        }
      }

      SAFE_DELAY_MS(showGap);
    }

    // Wyczyść ewentualne zaległe duplikaty przed fazą gracza!
    SAFE_DELAY_MS(250);
    flushEventQueue();
    resetPodTracking();

    // ═══ FAZA 2: ODTWARZANIE PRZEZ GRACZA ═══
    for (uint8_t i = 0; i < numActivePods; i++) {
      lightPod(activePods[i], gameColor, 0);  // timeout=0: świecą do trafienia
      SAFE_DELAY_MS(15);                      // rozłożenie pakietów NRF24
    }

    bool          pendingRelight[MAX_PODS + 1] = {false};
    unsigned long relightStartMs[MAX_PODS + 1] = {0};

    uint8_t expectedIdx = 0;
    bool    inputOk     = true;

    while (expectedIdx < seqLen) {
      if (checkStopRequest()) return;

      // Ponownie zapal trafiony pod po 180ms (umożliwia powtórzenia w tej samej rundzie)
      unsigned long now = millis();
      for (uint8_t i = 0; i < numActivePods; i++) {
        uint8_t pid = activePods[i];
        if (pendingRelight[pid] && (now - relightStartMs[pid]) >= 180) {
          pendingRelight[pid] = false;
          lightPod(pid, gameColor, 0);
        }
      }

      SlavePacket evt;
      if (xQueueReceive(xQueueGameEvents, &evt, pdMS_TO_TICKS(10)) == pdTRUE) {
        if (!acceptPodEvent(evt)) continue;

        if (evt.eventId == EVT_HIT) {
          if (evt.slaveId == sequence[expectedIdx]) {
            expectedIdx++;
            totalHits++;
            sendBleNotify(BLE_HIT, evt.slaveId, evt.reactionTime, 0);

            if (expectedIdx < seqLen) {
              pendingRelight[evt.slaveId] = true;
              relightStartMs[evt.slaveId] = millis();
            }
          } else {
            totalMisses++;
            sendBleNotify(BLE_MISS, evt.slaveId, 0, 0);
            inputOk = false;
            break;
          }
        }
      }
    }

    allPodsOff();
    SAFE_DELAY_MS(150);
    flushEventQueue();

    if (!inputOk) return;

    // Runda ukończona poprawnie
    score1++;
    sendBleNotify(BLE_ROUND_OK, 0, seqLen, 0);
    Serial.printf("[GRA] Simon Says runda %u zaliczona! Wynik=%d\n", seqLen, score1);

    // Krótki zielony błysk potwierdzenia rundy
    for (uint8_t i = 0; i < numActivePods; i++) {
      lightPod(activePods[i], 0x02, 300);
      SAFE_DELAY_MS(10);
    }
    SAFE_DELAY_MS(400);
    flushEventQueue();
    resetPodTracking();

    if (seqLen >= 120) return;
  }
}

/* ---------------------------------------------------------------------------
 *  TRYB 3: BAZA SPRINT (Home Base / Shuttle Drill)
 *
 *  Pod activePods[0] (zwykle Master ID=1) pełni rolę BAZY (Kolor 2).
 *  Pozostałe pody (1..N-1) są CELAMI (Kolor 1).
 *  Gracz na zmianę uderza: losowy CEL → BAZA → losowy CEL → BAZA.
 * --------------------------------------------------------------------------- */
void runHomeBase() {
  Serial.println("[GRA] Tryb: Home Base (Baza Sprint)");
  if (numActivePods < 2) {
    Serial.println("[GRA] Baza Sprint wymaga minimum 2 podów!");
    return;
  }

  unsigned long gameStartMs = millis();
  uint8_t basePod     = activePods[0];
  uint8_t targetColor = getColor1(gameColors);
  uint8_t baseColor   = getColor2(gameColors);
  bool    penalizeMiss = (gameFlags & FLAG_MISS_PENALTY) != 0;

  bool    nextIsBase  = false;  // Zaczynamy od celu
  uint8_t lastTarget  = 0;
  uint8_t currentPod  = 0;
  bool    waiting     = false;

  unsigned long delayStartMs  = millis();
  unsigned long delayTargetMs = hwRandom(gameDelMin, gameDelMax);

  while (true) {
    if (checkStopRequest()) break;
    if (checkGameLimits(gameStartMs)) break;

    SlavePacket evt;
    while (xQueueReceive(xQueueGameEvents, &evt, 0) == pdTRUE) {
      if (!acceptPodEvent(evt)) continue;

      if (evt.eventId == EVT_HIT) {
        totalHits++;
        score1++;
        sendBleNotify(BLE_HIT, evt.slaveId, evt.reactionTime, 0);
      } else if (evt.eventId == EVT_MISS) {
        totalMisses++;
        if (penalizeMiss) score1--;
        sendBleNotify(BLE_MISS, evt.slaveId, 0, 0);
      }

      nextIsBase    = !nextIsBase;
      waiting       = false;
      delayStartMs  = millis();
      delayTargetMs = hwRandom(gameDelMin, gameDelMax);

      if (checkGameLimits(gameStartMs)) return;
    }

    // Safety timeout
    if (waiting && gameTimeout > 0 && currentPod > 0) {
      if ((millis() - podLitTimeMs[currentPod]) >= (unsigned long)gameTimeout + SAFETY_EXTRA_MS) {
        podIsLit[currentPod]       = false;
        podExpectedSeq[currentPod] = 0;
        totalMisses++;
        if (penalizeMiss) score1--;
        sendBleNotify(BLE_MISS, currentPod, 0, 0);

        nextIsBase    = !nextIsBase;
        waiting       = false;
        delayStartMs  = millis();
        delayTargetMs = hwRandom(gameDelMin, gameDelMax);
      }
    }

    if (!waiting && (millis() - delayStartMs) >= delayTargetMs) {
      if (nextIsBase) {
        currentPod = basePod;
        lightPod(currentPod, baseColor, gameTimeout);
      } else {
        // Wylosuj pod z puli celów (indeksy 1..numActivePods-1)
        uint8_t candidates[MAX_PODS];
        uint8_t count = 0;
        for (uint8_t i = 1; i < numActivePods; i++) {
          if (numActivePods <= 2 || activePods[i] != lastTarget) {
            candidates[count++] = activePods[i];
          }
        }
        currentPod = candidates[hwRandom(0, count - 1)];
        lastTarget = currentPod;
        lightPod(currentPod, targetColor, gameTimeout);
      }
      waiting = true;
    }

    SAFE_DELAY_MS(5);
  }
}

/* ---------------------------------------------------------------------------
 *  TRYB 4: STREFA 1v1 (Duel Zones — prawdziwy Multiplayer 1v1)
 *
 *  Pody dzielone są na dwie rozłączne strefy:
 *    - Strefa G1: activePods[0 .. half-1]      (Kolor P1)
 *    - Strefa G2: activePods[half .. N-1]      (Kolor P2)
 *  Każdy gracz ma własny niezależny pod w swojej strefie — zero kolizji ról!
 *  Wymaga minimum 4 podów (po >=2 na gracza).
 * --------------------------------------------------------------------------- */
void runDuelZones() {
  Serial.println("[GRA] Tryb: Duel Zones (Strefa 1v1)");
  if (numActivePods < 4) {
    Serial.println("[GRA] Strefa 1v1 wymaga minimum 4 podów!");
    return;
  }

  unsigned long gameStartMs = millis();
  uint8_t half = numActivePods / 2;
  uint8_t pColor[2]     = { getColor1(gameColors), getColor2(gameColors) };
  bool    noRepeat      = (gameFlags & FLAG_NO_REPEAT) != 0;
  bool    penalizeMiss  = (gameFlags & FLAG_MISS_PENALTY) != 0;

  bool          pWaiting[2]    = { false, false };
  uint8_t       pCurrentPod[2] = { 0, 0 };
  uint8_t       pLastPod[2]    = { 0, 0 };
  unsigned long pDelayStart[2] = { millis(), millis() };
  unsigned long pDelayMs[2]    = { hwRandom(gameDelMin, gameDelMax), hwRandom(gameDelMin, gameDelMax) };

  auto getZoneOwner = [&](uint8_t podId) -> int8_t {
    for (uint8_t i = 0; i < half; i++) {
      if (activePods[i] == podId) return 0;
    }
    for (uint8_t i = half; i < numActivePods; i++) {
      if (activePods[i] == podId) return 1;
    }
    return -1;
  };

  auto pickZonePod = [&](uint8_t playerIdx) -> uint8_t {
    uint8_t startIdx = (playerIdx == 0) ? 0 : half;
    uint8_t endIdx   = (playerIdx == 0) ? half : numActivePods;
    uint8_t zoneSize = endIdx - startIdx;
    uint8_t candidates[MAX_PODS];
    uint8_t count = 0;

    for (uint8_t i = startIdx; i < endIdx; i++) {
      if (!noRepeat || zoneSize < 2 || activePods[i] != pLastPod[playerIdx]) {
        candidates[count++] = activePods[i];
      }
    }
    if (count == 0) return activePods[startIdx];
    return candidates[hwRandom(0, count - 1)];
  };

  while (true) {
    if (checkStopRequest()) break;
    if (checkGameLimits(gameStartMs)) break;

    // --- Zdarzenia od obu stref ---
    SlavePacket evt;
    while (xQueueReceive(xQueueGameEvents, &evt, 0) == pdTRUE) {
      if (!acceptPodEvent(evt)) continue;

      int8_t owner = getZoneOwner(evt.slaveId);
      if (owner < 0) continue;

      uint8_t playerId = (uint8_t)(owner + 1);
      if (evt.eventId == EVT_HIT) {
        totalHits++;
        if (owner == 0) score1++; else score2++;
        sendBleNotify(BLE_HIT, evt.slaveId, evt.reactionTime, playerId);
      } else if (evt.eventId == EVT_MISS) {
        totalMisses++;
        if (penalizeMiss) {
          if (owner == 0) score1--; else score2--;
        }
        sendBleNotify(BLE_MISS, evt.slaveId, 0, playerId);
      }

      pWaiting[owner]    = false;
      pDelayStart[owner] = millis();
      pDelayMs[owner]    = hwRandom(gameDelMin, gameDelMax);

      if (checkGameLimits(gameStartMs)) return;
    }

    // --- Niezależna obsługa safety timeout i kolejnego zapalenia dla każdego gracza ---
    unsigned long now = millis();
    for (uint8_t p = 0; p < 2; p++) {
      if (pWaiting[p] && gameTimeout > 0 && pCurrentPod[p] > 0) {
        if ((now - podLitTimeMs[pCurrentPod[p]]) >= (unsigned long)gameTimeout + SAFETY_EXTRA_MS) {
          uint8_t pid = pCurrentPod[p];
          podIsLit[pid]       = false;
          podExpectedSeq[pid] = 0;
          totalMisses++;
          if (penalizeMiss) {
            if (p == 0) score1--; else score2--;
          }
          sendBleNotify(BLE_MISS, pid, 0, p + 1);

          pWaiting[p]    = false;
          pDelayStart[p] = now;
          pDelayMs[p]    = hwRandom(gameDelMin, gameDelMax);
        }
      }

      if (!pWaiting[p] && (now - pDelayStart[p]) >= pDelayMs[p]) {
        uint8_t pod = pickZonePod(p);
        pCurrentPod[p] = pod;
        pLastPod[p]    = pod;
        pWaiting[p]    = true;
        lightPod(pod, pColor[p], gameTimeout);
      }
    }

    SAFE_DELAY_MS(5);
  }
}

/* ---------------------------------------------------------------------------
 *  TRYB 5: TURBO PRZETRWANIE (Speed Ramp)
 *
 *  Każde trafienie przyspiesza grę o 5% (do min. 350 ms).
 *  scoreLim określa liczbę żyć (domyślnie 3), zapisywaną na bieżąco w score2.
 *  Utrata wszystkich żyć (score2 == 0) kończy grę.
 * --------------------------------------------------------------------------- */
void runSpeedRamp() {
  Serial.println("[GRA] Tryb: Speed Ramp (Turbo Przetrwanie)");
  unsigned long gameStartMs = millis();

  uint8_t  color          = getColor1(gameColors);
  bool     noRepeat       = (gameFlags & FLAG_NO_REPEAT) != 0;
  uint16_t currentTimeout = (gameTimeout >= 400) ? gameTimeout : 1500;
  uint16_t currentDelMin  = gameDelMin;
  uint16_t currentDelMax  = gameDelMax;

  score2 = (gameScoreLim > 0) ? (int16_t)gameScoreLim : 3;  // Liczba żyć

  bool          waiting       = false;
  uint8_t       currentPod    = 0;
  uint8_t       lastLitPod    = 0;
  unsigned long delayStartMs  = millis();
  unsigned long delayTargetMs = hwRandom(currentDelMin, currentDelMax);

  while (true) {
    if (checkStopRequest()) break;
    if (checkGameLimits(gameStartMs)) break;
    if (score2 <= 0) break;

    SlavePacket evt;
    while (xQueueReceive(xQueueGameEvents, &evt, 0) == pdTRUE) {
      if (!acceptPodEvent(evt)) continue;

      if (evt.eventId == EVT_HIT) {
        totalHits++;
        score1++;
        // Przyspiesz grę o 5% po każdym trafieniu
        uint16_t nextT = (uint16_t)(((unsigned long)currentTimeout * 95UL) / 100UL);
        currentTimeout = (nextT < 350) ? 350 : nextT;
        uint16_t nextD = (uint16_t)(((unsigned long)currentDelMax * 95UL) / 100UL);
        currentDelMax  = (nextD < currentDelMin) ? currentDelMin : nextD;

        sendBleNotify(BLE_HIT, evt.slaveId, evt.reactionTime, 0);
      } else if (evt.eventId == EVT_MISS) {
        totalMisses++;
        if (score2 > 0) score2--;
        sendBleNotify(BLE_MISS, evt.slaveId, 0, 0);
        if (score2 <= 0) return;
      }

      waiting       = false;
      delayStartMs  = millis();
      delayTargetMs = hwRandom(currentDelMin, currentDelMax);
    }

    if (waiting && currentPod > 0) {
      if ((millis() - podLitTimeMs[currentPod]) >= (unsigned long)currentTimeout + SAFETY_EXTRA_MS) {
        podIsLit[currentPod]       = false;
        podExpectedSeq[currentPod] = 0;
        totalMisses++;
        if (score2 > 0) score2--;
        sendBleNotify(BLE_MISS, currentPod, 0, 0);
        if (score2 <= 0) return;

        waiting       = false;
        delayStartMs  = millis();
        delayTargetMs = hwRandom(currentDelMin, currentDelMax);
      }
    }

    if (!waiting && (millis() - delayStartMs) >= delayTargetMs) {
      currentPod = pickRandomPod(noRepeat ? lastLitPod : 0);
      if (currentPod > 0) {
        lastLitPod = currentPod;
        waiting    = true;
        lightPod(currentPod, color, currentTimeout);
      }
    }

    SAFE_DELAY_MS(5);
  }
}

/* ---------------------------------------------------------------------------
 *  TRYB 6: WYŚCIG KOLORÓW (Color Party — 2 do 6 graczy)
 *
 *  gameColors przechowuje liczbę graczy (2..6). Minimalna liczba podów = liczba graczy.
 *  Każdy gracz ma własny unikalny kolor z PARTY_COLORS[0..5].
 *  Jednocześnie może świecić do numPlayers podów (każdy gracz ma aktywny kolor,
 *  losowo przeskakujący po wolnych podach po trafieniu lub upływie timeoutu).
 *  Wygrywa gracz z największą liczbą trafień swojego koloru po upływie czasu gry.
 * --------------------------------------------------------------------------- */
void runColorParty() {
  uint8_t numPlayers = gameColors;
  if (numPlayers < 2) numPlayers = 2;
  if (numPlayers > MAX_PARTY_PLAYERS) numPlayers = MAX_PARTY_PLAYERS;
  partyPlayerCount = numPlayers;

  Serial.printf("[GRA] Tryb: Color Party (%u graczy, %u podów)\n", numPlayers, numActivePods);

  if (numActivePods < numPlayers) {
    Serial.println("[GRA] Za mało podów dla wybranej liczby graczy!");
    return;
  }

  unsigned long gameStartMs   = millis();
  uint16_t      colorDuration = (gameTimeout >= 300) ? gameTimeout : 2000;
  uint16_t      minGap        = (gameDelMin > 0) ? gameDelMin : 200;
  uint16_t      maxGap        = (gameDelMax >= minGap) ? gameDelMax : (minGap + 300);

  uint8_t       playerLitCount[MAX_PARTY_PLAYERS + 1] = {0};
  unsigned long podReadyAtMs[MAX_PODS + 1]            = {0};
  unsigned long lastSpawnMs                           = 0;

  // Rozłóż startowe zapalenia co 80 ms (ograniczenie kolizji NRF24)
  unsigned long initNow = millis();
  for (uint8_t i = 0; i < numActivePods; i++) {
    podReadyAtMs[activePods[i]] = initNow + (unsigned long)i * 80UL;
  }

  auto countTotalLit = [&]() -> uint8_t {
    uint8_t lit = 0;
    for (uint8_t i = 0; i < numActivePods; i++) {
      if (podIsLit[activePods[i]]) lit++;
    }
    return lit;
  };

  auto pickFairPlayer = [&]() -> uint8_t {
    // Preferuj graczy, którzy aktualnie nie mają żadnego zapalonego poda
    uint8_t candidates[MAX_PARTY_PLAYERS];
    uint8_t count = 0;
    for (uint8_t p = 1; p <= numPlayers; p++) {
      if (playerLitCount[p] == 0) {
        candidates[count++] = p;
      }
    }
    if (count > 0) {
      return candidates[hwRandom(0, count - 1)];
    }
    return (uint8_t)hwRandom(1, numPlayers);
  };

  while (true) {
    if (checkStopRequest()) break;
    if (checkGameLimits(gameStartMs)) break;

    unsigned long now = millis();

    // --- Przetwarzanie zdarzeń od podów ---
    SlavePacket evt;
    while (xQueueReceive(xQueueGameEvents, &evt, 0) == pdTRUE) {
      if (!acceptPodEvent(evt)) continue;

      uint8_t owner = podAssignedPlayer[evt.slaveId];
      podAssignedPlayer[evt.slaveId] = 0;
      if (owner >= 1 && owner <= numPlayers && playerLitCount[owner] > 0) {
        playerLitCount[owner]--;
      }

      if (evt.eventId == EVT_HIT && owner >= 1 && owner <= numPlayers) {
        totalHits++;
        partyScores[owner]++;
        sendBleNotifyRaw(BLE_HIT, evt.slaveId, evt.reactionTime, owner,
                         partyScores[owner], (int16_t)totalHits);
      } else if (evt.eventId == EVT_MISS && owner >= 1 && owner <= numPlayers) {
        totalMisses++;
        sendBleNotifyRaw(BLE_MISS, evt.slaveId, 0, owner,
                         partyScores[owner], (int16_t)totalHits);
      }

      podReadyAtMs[evt.slaveId] = millis() + hwRandom(minGap, maxGap);
    }

    // --- Safety timeout dla każdego zapalonego poda ---
    now = millis();
    unsigned long safetyLimit = (unsigned long)colorDuration + SAFETY_EXTRA_MS;
    for (uint8_t i = 0; i < numActivePods; i++) {
      uint8_t pid = activePods[i];
      if (podIsLit[pid] && (now - podLitTimeMs[pid]) >= safetyLimit) {
        podIsLit[pid]       = false;
        podExpectedSeq[pid] = 0;

        uint8_t owner = podAssignedPlayer[pid];
        podAssignedPlayer[pid] = 0;
        if (owner >= 1 && owner <= numPlayers && playerLitCount[owner] > 0) {
          playerLitCount[owner]--;
        }

        totalMisses++;
        if (owner >= 1 && owner <= numPlayers) {
          sendBleNotifyRaw(BLE_MISS, pid, 0, owner,
                           partyScores[owner], (int16_t)totalHits);
        }
        podReadyAtMs[pid] = now + hwRandom(minGap, maxGap);
        Serial.printf("[GRA] Color Party safety timeout poda %u\n", pid);
      }
    }

    // --- Zapalaj pody aż do limitu numPlayers (z min. 40ms odstępem między pakietami NRF) ---
    if (countTotalLit() < numPlayers && (now - lastSpawnMs) >= 40) {
      uint8_t readyPods[MAX_PODS];
      uint8_t numReady = 0;
      for (uint8_t i = 0; i < numActivePods; i++) {
        uint8_t pid = activePods[i];
        if (!podIsLit[pid] && (long)(now - podReadyAtMs[pid]) >= 0) {
          readyPods[numReady++] = pid;
        }
      }

      if (numReady > 0) {
        uint8_t pod    = readyPods[hwRandom(0, numReady - 1)];
        uint8_t player = pickFairPlayer();
        uint8_t color  = PARTY_COLORS[player - 1];

        podAssignedPlayer[pod] = player;
        playerLitCount[player]++;
        lightPod(pod, color, colorDuration, false);
        lastSpawnMs = now;
      }
    }

    SAFE_DELAY_MS(5);
  }
}

/* ===========================================================================
 *  SEKCJA 13: ZADANIE FreeRTOS — SILNIK GRY (Główna Maszyna Stanów)
 * =========================================================================== */
void taskGameEngine(void *param) {
  Serial.println("[ENGINE] Silnik gry uruchomiony");

  while (true) {
    gameState = STATE_IDLE;
    Serial.println("[ENGINE] Stan: IDLE, oczekuję na komendę BLE...");

    GameSchema schema;
    if (xQueueReceive(xQueueBleRx, &schema, portMAX_DELAY) != pdTRUE) continue;

    Serial.printf("[ENGINE] Odebrano CMD=0x%02X MODE=%u\n", schema.cmdId, schema.mode);

    if (schema.cmdId == BLE_CMD_PING) {
      decodePodsMask(schema.pods);
      Serial.printf("[ENGINE] Ping %u podów\n", numActivePods);
      for (uint8_t i = 0; i < numActivePods; i++) {
        sendPacketToPod(activePods[i], CMD_PING, 0x07, 0, allocateSeqId());
        SAFE_DELAY_MS(40);
      }
      continue;
    }

    if (schema.cmdId == BLE_CMD_STOP) {
      allPodsOff();
      continue;
    }

    if (schema.cmdId == BLE_CMD_TEST_LED) {
      uint8_t  target = schema.mode;           // 0=wszystkie, 1=Master, 2..16=Slave
      uint8_t  color  = schema.colors & 0x07;  // 0=Zgaś, 1..7=kolor RGB
      uint16_t onTime = schema.timeout;        // 0=świeci ciągle do wyłączenia/wciśnięcia

      Serial.printf("[ENGINE] TEST_LED: pod=%u kolor=0x%02X czas=%ums\n", target, color, onTime);

      if (color == 0) {
        if (target == 0) {
          allPodsOff();
        } else if (target <= MAX_PODS) {
          sendPacketToPod(target, CMD_OFF, 0, 0, allocateSeqId());
        }
      } else {
        if (target == 0) {
          sendPacketToPod(MASTER_ID, CMD_LIGHT, color, onTime, allocateSeqId());
          for (uint8_t id = 2; id <= 10; id++) {
            sendPacketToPod(id, CMD_LIGHT, color, onTime, allocateSeqId());
          }
        } else if (target <= MAX_PODS) {
          sendPacketToPod(target, CMD_LIGHT, color, onTime, allocateSeqId());
        }
      }
      continue;
    }

    if (schema.cmdId != BLE_CMD_START) continue;

    // --- Inicjalizacja gry ---
    gameMode     = schema.mode;
    gamePodsMask = schema.pods;
    gameTimeLim  = schema.timeLim;
    gameScoreLim = schema.scoreLim;
    gameTimeout  = schema.timeout;
    gameDelMin   = schema.delMin;
    gameDelMax   = (schema.delMax >= schema.delMin) ? schema.delMax : schema.delMin;
    gameColors   = schema.colors;
    gameFlags    = schema.flags;

    decodePodsMask(gamePodsMask);
    if (numActivePods == 0) {
      Serial.println("[ENGINE] Błąd: brak aktywnych podów w masce!");
      sendGameOverNotify();
      continue;
    }

    score1           = 0;
    score2           = 0;
    partyPlayerCount = 0;
    memset(partyScores, 0, sizeof(partyScores));
    totalHits        = 0;
    totalMisses      = 0;
    allPodsOff();
    SAFE_DELAY_MS(80);
    flushEventQueue();

    Serial.printf("[ENGINE] START: MODE=%u Pods=%u Time=%us Score=%u TO=%ums Flags=0x%02X\n",
                  gameMode, numActivePods, gameTimeLim, gameScoreLim, gameTimeout, gameFlags);

    gameState = STATE_RUNNING;

    switch (gameMode) {
      case MODE_RANDOM:      runRandomStrike(); break;
      case MODE_SEQUENCE:    runSequence();     break;
      case MODE_HOME_BASE:   runHomeBase();     break;
      case MODE_DUEL_ZONES:  runDuelZones();    break;
      case MODE_SPEED_RAMP:  runSpeedRamp();    break;
      case MODE_COLOR_PARTY: runColorParty();   break;
      default:
        Serial.printf("[ENGINE] Nieznany tryb gry: %u\n", gameMode);
        break;
    }

    gameState = STATE_GAME_OVER;
    Serial.printf("[ENGINE] Game Over! S1=%d S2=%d Hits=%u Misses=%u\n",
                  score1, score2, totalHits, totalMisses);

    allPodsOff();
    SAFE_DELAY_MS(100);
    flushEventQueue();
    sendGameOverNotify();
  }
}

/* ===========================================================================
 *  SEKCJA 14: setup() I loop()
 * =========================================================================== */
void setup() {
  Serial.begin(115200);
  delay(400);
  Serial.println("\n=== PodTrainer Master v2.0 (ESP32-C3 + NRF24 + BLE) ===");

  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  pinMode(PIN_SWITCH, INPUT_PULLUP);
  setLed(0x00);

  // --- NRF24L01 ---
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
  uint8_t initTxAddr[5];
  makeSlaveAddr(2, initTxAddr);
  radio.openWritingPipe(initTxAddr);
  radio.openReadingPipe(1, ADDR_TO_MASTER);
  radio.startListening();
  Serial.printf("[INIT] NRF24 OK (chip=%d pVar=%d ch=%d pw=%d rate=%d pa=%d crc=%d ack=1)\n",
                radio.isChipConnected() ? 1 : 0,
                radio.isPVariant() ? 1 : 0,
                radio.getChannel(),
                radio.getPayloadSize(),
                (int)radio.getDataRate(),
                (int)radio.getPALevel(),
                (int)radio.getCRCLength());

  // --- BLE ---
  BLEDevice::init("PodTrainer");
  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());

  BLEService *pService = pServer->createService(SERVICE_UUID);
  pTxCharacteristic = pService->createCharacteristic(
    TX_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  pTxCharacteristic->addDescriptor(new BLE2902());

  BLECharacteristic *pRxCharacteristic = pService->createCharacteristic(
    RX_UUID, BLECharacteristic::PROPERTY_WRITE);
  pRxCharacteristic->setCallbacks(new RxCallbacks());

  pService->start();

  // Rozdziel pakiet reklamowy (limit 31 B w BLE legacy):
  // - główny ADV: Flags (3 B) + 128-bit Service UUID (18 B) = 21 B
  // - Scan Response: pełna nazwa "PodTrainer" (12 B)
  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();

  BLEAdvertisementData advData;
  advData.setFlags(0x06);
  advData.setCompleteServices(BLEUUID(SERVICE_UUID));

  BLEAdvertisementData scanRespData;
  scanRespData.setName("PodTrainer");

  pAdvertising->setAdvertisementData(advData);
  pAdvertising->setScanResponseData(scanRespData);
  pAdvertising->setScanResponse(true);
  BLEDevice::startAdvertising();
  Serial.println("[INIT] BLE advertising uruchomiony jako 'PodTrainer'");

  // --- Kolejki i zadania FreeRTOS (powiększone stosy dla bezpieczeństwa Serial.printf) ---
  xQueueBleRx      = xQueueCreate(4,  sizeof(GameSchema));
  xQueueNrfTx      = xQueueCreate(24, sizeof(MasterPacket));
  xQueueGameEvents = xQueueCreate(24, sizeof(SlavePacket));
  xQueueLocalCmd   = xQueueCreate(8,  sizeof(MasterPacket));

  if (!xQueueBleRx || !xQueueNrfTx || !xQueueGameEvents || !xQueueLocalCmd) {
    Serial.println("[INIT] BŁĄD: Nie udało się utworzyć kolejek FreeRTOS!");
    while (true) { delay(1000); }
  }

  xTaskCreate(taskNrf,        "NRF",    4096, nullptr, 2, &hTaskNrf);
  xTaskCreate(taskLocalPod,   "LOCAL",  4096, nullptr, 2, &hTaskLocalPod);
  xTaskCreate(taskGameEngine, "ENGINE", 6144, nullptr, 1, &hTaskGameEngine);

  setLed(0x02);
  delay(250);
  setLed(0x00);
  Serial.println("[INIT] Master v2.0 gotowy.");
}

void loop() {
  // Bezpieczne wznowienie advertisingu poza kontekstem callbacku BLE
  if (bleNeedRestartAdv && !bleConnected) {
    bleNeedRestartAdv = false;
    SAFE_DELAY_MS(300);
    BLEDevice::startAdvertising();
    Serial.println("[BLE] Wznowiono advertising");
  }
  SAFE_DELAY_MS(100);
}
