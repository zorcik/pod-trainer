/*******************************************************************************
 * PodTrainer - MASTER Firmware (pod_master.ino)
 * Target: ESP32-C3 (Arduino Core)
 * 
 * Urządzenie nadrzędne systemu PodTrainer.
 * - Zarządza komunikacją BLE z aplikacją mobilną (Nordic UART Service)
 * - Kontroluje komunikację NRF24L01 z urządzeniami Slave (ID 2-16)
 * - Uruchamia silnik gry (Game Engine) z 3 trybami gry
 * - Fizycznie uczestniczy w grze jako Pod ID=1 (wirtualizacja przez kolejkę)
 * 
 * Architektura: FreeRTOS — 3 zadania + 4 kolejki, brak blokowania w pętli gry
 * 
 * Autor: PodTrainer Firmware Generator
 * Wersja: 1.0
 ******************************************************************************/

#include <SPI.h>
#include <RF24.h>
#include <nRF24L01.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

/* ===========================================================================
 *  SEKCJA 1: DEFINICJE PINÓW
 *  Zablokowana konfiguracja sprzętowa (doc 01 - Architecture_Hardware)
 *  Identyczna dla Mastera i wszystkich Slave'ów.
 * =========================================================================== */
#define PIN_NRF_MISO  3   // SPI MISO → NRF24L01
#define PIN_NRF_MOSI  4   // SPI MOSI → NRF24L01
#define PIN_NRF_SCK   2   // SPI Clock → NRF24L01
#define PIN_NRF_CSN   8   // SPI Chip Select → NRF24L01
#define PIN_NRF_CE    7   // Chip Enable → NRF24L01

#define PIN_LED_R     5   // LED Czerwona (HIGH = włączona)
#define PIN_LED_G     9   // LED Zielona  (HIGH = włączona)
#define PIN_LED_B     10  // LED Niebieska (HIGH = włączona)

#define PIN_SWITCH    20  // Przycisk — aktywny LOW, debouncing sprzętowy

/* ===========================================================================
 *  SEKCJA 2: KONFIGURACJA NRF24L01
 * =========================================================================== */
#define NRF_CHANNEL   108  // Kanał RF powyżej pasma WiFi (mniej zakłóceń)
#define MASTER_ID     1    // Master zawsze ma ID = 1

// Adresy 5-bajtowe dla dwóch pipe'ów komunikacyjnych
const uint8_t ADDR_TO_SLAVES[5] = {0xF0, 0xF0, 0xF0, 0xF0, 0xA1};  // Master TX → Slave RX
const uint8_t ADDR_TO_MASTER[5] = {0xF0, 0xF0, 0xF0, 0xF0, 0xB1};  // Slave TX  → Master RX

RF24 radio(PIN_NRF_CE, PIN_NRF_CSN);

/* ===========================================================================
 *  SEKCJA 3: UUID-y BLE (Nordic UART Service — NUS)
 *  Zgodne z doc 03 - BLE_Game_Engine
 * =========================================================================== */
#define SERVICE_UUID   "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define RX_UUID        "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"  // App → Master (Write)
#define TX_UUID        "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"  // Master → App (Notify)

BLEServer         *pServer           = nullptr;
BLECharacteristic *pTxCharacteristic = nullptr;
volatile bool      bleConnected      = false;

/* ===========================================================================
 *  SEKCJA 4: STAŁE PROTOKOŁU
 *  Komendy Master → Slave (NRF24) i zdarzenia Slave → Master
 * =========================================================================== */

// Komendy Mastera (CMD_ID w pakiecie NRF24, doc 02)
#define CMD_PING    10   // Identyfikacja — Slave miga w odpowiedzi
#define CMD_LIGHT   11   // Zapal LED — rozpocznij pomiar reakcji
#define CMD_OFF     12   // Zgaś LED natychmiast

// Zdarzenia Slave'a (EVENT_ID w pakiecie zwrotnym, doc 02)
#define EVT_HIT     21   // Trafienie — gracz wcisnął przycisk w czasie
#define EVT_MISS    22   // Pudło — upłynął czas bez reakcji

// Typy notyfikacji BLE (Master → App, doc 03)
#define BLE_GAME_OVER  0x20  // Koniec gry
#define BLE_HIT        0x21  // Trafienie + czas reakcji
#define BLE_MISS       0x22  // Pudło

// Komendy BLE (App → Master, bajt 0 Game Schema, doc 03)
#define BLE_CMD_PING   0x10  // Ping/Identyfikacja podów
#define BLE_CMD_START  0x11  // Start gry z pełnym schematem
#define BLE_CMD_STOP   0x12  // Natychmiastowe zatrzymanie gry

// Tryby gry (bajt MODE, doc 03 / doc 05)
#define MODE_RANDOM    1     // Random Strike — losowe zapalanie
#define MODE_SEQUENCE  2     // Sequence (Simon Says) — pamięć sekwencji
#define MODE_TUG       3     // Tug of War — przeciąganie liny

// Flagi modyfikatorów gry (bajt FLAGS, doc 05)
#define FLAG_MISS_PENALTY  0x01  // Bit 0: MISS odejmuje punkt
#define FLAG_FOUL_PENALTY  0x02  // Bit 1: Uderzenie cudzego koloru odejmuje punkt
#define FLAG_MULTI_LIGHT   0x04  // Bit 2: Wiele podów świeci jednocześnie

/* ===========================================================================
 *  SEKCJA 5: STRUKTURY DANYCH (packed)
 *
 *  Układ bajtów MUSI odpowiadać dokumentacji protokołu NRF24 (doc 02)
 *  i schematu BLE (doc 03). ESP32 jest little-endian, więc pola uint16_t
 *  są zapisywane w pamięci jako [bajt niższy, bajt wyższy].
 * =========================================================================== */

/**
 * Pakiet Master → Slave przez NRF24 (5 bajtów).
 * Bajt 0: CMD_ID    — komenda (10/11/12)
 * Bajt 1: TARGET_ID — cel: 0=broadcast, 2-16=konkretny Slave
 * Bajt 2: COLOR     — maska bitowa koloru (bit0=R, bit1=G, bit2=B)
 * Bajty 3-4: ON_TIME — czas auto-wyłączenia w ms (little-endian)
 */
struct __attribute__((packed)) MasterPacket {
  uint8_t  cmdId;
  uint8_t  targetId;
  uint8_t  color;
  uint16_t onTime;
};

/**
 * Pakiet Slave → Master przez NRF24 (4 bajty).
 * Bajt 0: EVENT_ID      — zdarzenie (21=HIT, 22=MISS)
 * Bajt 1: SLAVE_ID      — ID nadawcy (1-16)
 * Bajty 2-3: REACTION   — czas reakcji w ms (little-endian)
 */
struct __attribute__((packed)) SlavePacket {
  uint8_t  eventId;
  uint8_t  slaveId;
  uint16_t reactionTime;
};

/**
 * Schemat Gry — 16-bajtowa struktura otrzymywana z aplikacji przez BLE.
 * Opis pól zgodny z doc 03 (Zunifikowany Schemat Gry).
 * Wszystkie wartości uint16_t kodowane jako Little-Endian (doc 05).
 */
struct __attribute__((packed)) GameSchema {
  uint8_t  cmdId;      // Bajt 0:  0x10=Ping, 0x11=Start, 0x12=Stop
  uint8_t  mode;       // Bajt 1:  1=Random, 2=Sequence, 3=Tug of War
  uint16_t pods;       // Bajty 2-3:  Maska aktywnych podów (bit0=ID1..bit15=ID16)
  uint16_t timeLim;    // Bajty 4-5:  Limit czasu gry w sekundach (0=brak)
  uint16_t scoreLim;   // Bajty 6-7:  Limit punktów (0=brak)
  uint16_t timeout;    // Bajty 8-9:  Czas świecenia poda w ms
  uint16_t delMin;     // Bajty 10-11: Min. odstęp między zapaleniami w ms
  uint16_t delMax;     // Bajty 12-13: Max. odstęp między zapaleniami w ms
  uint8_t  colors;     // Bajt 14: Maska kolorów (≤0x07=single, >0x07=multiplayer)
  uint8_t  flags;      // Bajt 15: Flagi modyfikatorów gry
};

/* ===========================================================================
 *  SEKCJA 6: STAN SILNIKA GRY
 * =========================================================================== */

/** Stany maszyny stanów Game Engine. */
enum GameState { STATE_IDLE, STATE_RUNNING, STATE_GAME_OVER };
volatile GameState gameState = STATE_IDLE;

// Zdekodowane parametry bieżącej gry (wypełniane z GameSchema)
uint8_t  gameMode      = 0;
uint16_t gamePodsMask  = 0;
uint16_t gameTimeLim   = 0;     // sekundy
uint16_t gameScoreLim  = 0;
uint16_t gameTimeout   = 0;     // ms
uint16_t gameDelMin    = 0;     // ms
uint16_t gameDelMax    = 0;     // ms
uint8_t  gameColors    = 0;
uint8_t  gameFlags     = 0;

// Lista aktywnych podów (zdekodowana z maski bitowej)
uint8_t  activePods[16];         // Tablica ID aktywnych podów
uint8_t  numActivePods  = 0;     // Liczba aktywnych podów
bool     masterInGame   = false; // Czy Master (ID=1) jest w puli aktywnych?

// Śledzenie wyników (int16_t — wynik może być ujemny przy karach)
int16_t  score1       = 0;      // Wynik gracza 1 (lub jedynego gracza)
int16_t  score2       = 0;      // Wynik gracza 2 (tryb multiplayer)
uint16_t totalHits    = 0;      // Suma trafień
uint16_t totalMisses  = 0;      // Suma pudeł

// Śledzenie koloru przypisanego do każdego poda (multiplayer)
// Indeksowane ID poda (1-16), przechowuje maskę koloru
uint8_t  podAssignedColor[17] = {0};

// Stan lokalnego poda Mastera (używany przez taskLocalPod)
volatile bool masterSwitchPressed = false;

/* ===========================================================================
 *  SEKCJA 7: UCHWYTY FreeRTOS (kolejki i zadania)
 * =========================================================================== */

// ------- Kolejki -------
// BLE RX → Game Engine: przesyła odebrane schematy gry
QueueHandle_t xQueueBleRx      = nullptr;

// Game Engine → NRF TX: pakiety do wysłania do Slave'ów
QueueHandle_t xQueueNrfTx      = nullptr;

// NRF RX + lokalny ISR → Game Engine: zdarzenia od podów (HIT/MISS)
QueueHandle_t xQueueGameEvents = nullptr;

// Game Engine → lokalny handler poda Mastera (ID=1)
// KLUCZOWY ELEMENT ARCHITEKTURY: Master wysyła do siebie pakiety
// w IDENTYCZNYM formacie jak do Slave'ów przez NRF24
QueueHandle_t xQueueLocalCmd   = nullptr;

// ------- Uchwyty zadań -------
TaskHandle_t hTaskNrf        = nullptr;
TaskHandle_t hTaskLocalPod   = nullptr;
TaskHandle_t hTaskGameEngine = nullptr;

/* ===========================================================================
 *  SEKCJA 8: FUNKCJE POMOCNICZE
 * =========================================================================== */

/**
 * Wrapper na sprzętowy generator liczb losowych ESP32.
 * Zwraca wartość z zakresu [minVal, maxVal] włącznie.
 * Używa esp_random() — prawdziwy RNG, nie pseudo-losowy.
 */
uint32_t hwRandom(uint32_t minVal, uint32_t maxVal) {
  if (minVal >= maxVal) return minVal;
  return minVal + (esp_random() % (maxVal - minVal + 1));
}

/**
 * Ustaw stan diody RGB na podstawie 3-bitowej maski koloru.
 * Bit 0 = Czerwony (GPIO5), Bit 1 = Zielony (GPIO9), Bit 2 = Niebieski (GPIO10).
 * Stan HIGH = dioda włączona (zgodnie ze specyfikacją sprzętu).
 *
 * Kolory (doc 05):
 *   1=Czerwony, 2=Zielony, 3=Żółty(R+G), 4=Niebieski,
 *   5=Magenta(R+B), 6=Cyjan(G+B), 7=Biały(R+G+B), 0=Wyłączony
 */
void setLed(uint8_t colorMask) {
  digitalWrite(PIN_LED_R, (colorMask & 0x01) ? HIGH : LOW);
  digitalWrite(PIN_LED_G, (colorMask & 0x02) ? HIGH : LOW);
  digitalWrite(PIN_LED_B, (colorMask & 0x04) ? HIGH : LOW);
}

/**
 * Dekoduj 16-bitową maskę bitową podów na tablicę aktywnych ID.
 * Bit 0 → ID 1 (Master), Bit 1 → ID 2, ..., Bit 15 → ID 16.
 *
 * Przykład z doc 05: PODS = 0x003F → bity 0-5 → ID 1,2,3,4,5,6
 *
 * UWAGA: Operacje bitshiftingu — (1 << i) przesuwa jedynkę o i pozycji,
 * operator & sprawdza czy dany bit jest ustawiony w masce.
 */
void decodePodsMask(uint16_t mask) {
  numActivePods = 0;
  masterInGame  = false;
  for (uint8_t i = 0; i < 16; i++) {
    if (mask & (1 << i)) {
      activePods[numActivePods++] = i + 1;  // Bity 0-15 → ID 1-16
      if (i == 0) masterInGame = true;      // Bit 0 = Master (ID=1)
    }
  }
}

/**
 * Sprawdź czy bajt COLORS wskazuje na tryb multiplayer.
 * Singleplayer: kolory 1-7 (tylko dolny nibble, górny = 0).
 * Multiplayer: oba nibble niezerowe (np. 0x41 = Gracz1:Czerwony, Gracz2:Niebieski).
 *
 * Operacja bitowa: (colors & 0xF0) maskuje górne 4 bity (nibble gracza 2).
 */
bool isMultiplayer(uint8_t colors) {
  return (colors & 0xF0) != 0;
}

/** Wyodrębnij kolor Gracza 1 z bajtu COLORS (dolne 4 bity). */
uint8_t getP1Color(uint8_t colors) { return colors & 0x0F; }

/** Wyodrębnij kolor Gracza 2 z bajtu COLORS (górne 4 bity, przesunięte w prawo). */
uint8_t getP2Color(uint8_t colors) { return (colors >> 4) & 0x0F; }

/**
 * Wylosuj losowy pod z listy aktywnych podów.
 * Zwraca ID poda (1-16) lub 0 jeśli brak aktywnych.
 */
uint8_t pickRandomPod() {
  if (numActivePods == 0) return 0;
  return activePods[hwRandom(0, numActivePods - 1)];
}

/**
 * Wyślij pakiet komendy do konkretnego poda.
 *
 * KLUCZOWA LOGIKA WIRTUALIZACJI:
 * Jeśli targetId == MASTER_ID (1) → pakiet trafia do lokalnej kolejki
 * xQueueLocalCmd, gdzie jest obsługiwany przez taskLocalPod.
 * W przeciwnym razie → pakiet trafia do xQueueNrfTx i jest wysyłany
 * przez NRF24 do zdalnego Slave'a.
 *
 * W obu przypadkach format pakietu (MasterPacket) jest IDENTYCZNY.
 */
void sendToPod(uint8_t targetId, uint8_t cmdId, uint8_t color, uint16_t onTime) {
  MasterPacket pkt;
  pkt.cmdId    = cmdId;
  pkt.targetId = targetId;
  pkt.color    = color;
  pkt.onTime   = onTime;

  if (targetId == MASTER_ID) {
    // Przekieruj do lokalnego handlera poda (Master jako Pod ID=1)
    xQueueSend(xQueueLocalCmd, &pkt, pdMS_TO_TICKS(50));
  } else {
    // Przekieruj do nadajnika NRF24
    xQueueSend(xQueueNrfTx, &pkt, pdMS_TO_TICKS(50));
  }
}

/**
 * Wyłącz wszystkie pody — broadcast CMD_OFF.
 * Wysyła jeden pakiet broadcast (TARGET_ID=0) przez NRF24 do wszystkich Slave'ów
 * oraz osobny pakiet do lokalnego poda Mastera.
 */
void allPodsOff() {
  // Broadcast NRF24 (TARGET_ID=0 → wszyscy Slave'owie)
  MasterPacket pkt = {CMD_OFF, 0, 0, 0};
  xQueueSend(xQueueNrfTx, &pkt, pdMS_TO_TICKS(50));

  // Lokalny pod Mastera (jeśli uczestniczy w grze)
  if (masterInGame) {
    pkt.targetId = MASTER_ID;
    xQueueSend(xQueueLocalCmd, &pkt, pdMS_TO_TICKS(50));
  }
}

/**
 * Opróżnij kolejkę zdarzeń z nieaktualnych eventów.
 * Wywoływane między grami, aby stare zdarzenia nie wpływały na nową grę.
 */
void flushEventQueue() {
  SlavePacket evt;
  while (xQueueReceive(xQueueGameEvents, &evt, 0) == pdTRUE) {
    // Odrzuć nieaktualne zdarzenia
  }
}

/**
 * Wyślij notyfikację BLE do podłączonej aplikacji.
 *
 * WAŻNE: Czas reakcji jest kodowany BIG-ENDIAN (TIME_H, TIME_L)
 * zgodnie z formatem notyfikacji BLE (doc 03), w odróżnieniu od
 * Game Schema który jest Little-Endian!
 *
 * Format: [EVENT_ID, POD_ID, TIME_H, TIME_L]
 */
void sendBleNotify(uint8_t eventId, uint8_t podId, uint16_t reactionTime) {
  if (!bleConnected || !pTxCharacteristic) return;

  uint8_t data[4];
  data[0] = eventId;
  data[1] = podId;
  data[2] = (reactionTime >> 8) & 0xFF;  // Starszy bajt (big-endian)
  data[3] = reactionTime & 0xFF;          // Młodszy bajt
  pTxCharacteristic->setValue(data, 4);
  pTxCharacteristic->notify();
}

/**
 * Wyślij notyfikację Game Over przez BLE.
 * Format: [0x20, 0x00, 0x00, 0x00] (doc 03)
 */
void sendGameOverNotify() {
  if (!bleConnected || !pTxCharacteristic) return;

  uint8_t data[4] = {BLE_GAME_OVER, 0x00, 0x00, 0x00};
  pTxCharacteristic->setValue(data, 4);
  pTxCharacteristic->notify();
}

/* ===========================================================================
 *  SEKCJA 9: CALLBACKI BLE
 *
 *  Callbacki są wywoływane w kontekście wewnętrznego zadania FreeRTOS
 *  stosu BLE na ESP32. Muszą być szybkie i nieblokujące — jedynie
 *  kopiują dane do kolejki i kończą pracę.
 * =========================================================================== */

/**
 * Callback połączenia/rozłączenia serwera BLE.
 * Śledzi stan połączenia i automatycznie wznawia advertising po rozłączeniu.
 */
class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *pServer) override {
    bleConnected = true;
    Serial.println("[BLE] Klient połączony");
  }

  void onDisconnect(BLEServer *pServer) override {
    bleConnected = false;
    Serial.println("[BLE] Klient rozłączony, wznawiam advertising");
    // Natychmiast wznów advertising, aby urządzenie było ponownie widoczne
    BLEDevice::startAdvertising();
  }
};

/**
 * Callback zapisu do charakterystyki RX.
 *
 * Odbiera dane z aplikacji mobilnej (Game Schema) i przesyła je do
 * silnika gry przez kolejkę xQueueBleRx.
 *
 * Waliduje minimalny rozmiar payloadu. Dla komendy Ping (0x10) i Stop (0x12)
 * wystarczy sam bajt CMD. Dla Start (0x11) potrzebne jest pełne 16 bajtów.
 *
 * Bezpieczne kopiowanie: memcpy z danych BLE do struktury packed jest poprawne,
 * ponieważ ESP32 jest little-endian, a Game Schema też jest kodowany jako LE.
 */
class RxCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pCharacteristic) override {
    uint8_t *data = pCharacteristic->getData();
    size_t   len  = pCharacteristic->getLength();

    Serial.printf("[BLE] RX %d bajtów, CMD=0x%02X\n", len, len > 0 ? data[0] : 0);

    if (len < 1) return;

    GameSchema schema;
    memset(&schema, 0, sizeof(schema));

    if (len >= sizeof(GameSchema)) {
      // Pełny 16-bajtowy schemat — bezpośredni memcpy do struktury packed
      memcpy(&schema, data, sizeof(GameSchema));
    } else {
      // Częściowe dane (np. tylko CMD dla Ping/Stop)
      memcpy(&schema, data, len);
    }

    // Wyślij do silnika gry (nieblokujące, odrzuć jeśli kolejka pełna)
    xQueueSend(xQueueBleRx, &schema, 0);
  }
};

/* ===========================================================================
 *  SEKCJA 10: PRZERWANIE PRZYCISKU (ISR)
 *
 *  Wyzwalane zboczem opadającym (FALLING) na GPIO20.
 *  Przycisk jest aktywny LOW, debouncing rozwiązany sprzętowo (doc 01).
 *  
 *  ISR ustawia jedynie flagę volatile, którą odczytuje taskLocalPod.
 *  Minimalna ilość pracy w ISR — bez wywołań kolejek, bez Serial.
 *  
 *  Atrybut IRAM_ATTR umieszcza handler w RAM-ie dla szybszego wykonania.
 * =========================================================================== */
void IRAM_ATTR onSwitchPress() {
  masterSwitchPressed = true;
}

/* ===========================================================================
 *  SEKCJA 11: ZADANIE FreeRTOS — HANDLER RADIOWY NRF24
 *
 *  Łączy TX i RX w jednym zadaniu, ponieważ moduł nRF24L01 jest
 *  half-duplex — może być tylko w trybie TX lub RX w danym momencie.
 *  Domyślny tryb: RX (nasłuch odpowiedzi od Slave'ów).
 *
 *  Pętla:
 *  1. Sprawdź kolejkę TX (nieblokująco) → jeśli jest pakiet, wyślij
 *  2. Sprawdź czy przyszły dane RX → jeśli tak, wczytaj i przekaż do gry
 *  3. Oddaj CPU na 1ms (vTaskDelay)
 *
 *  WAŻNE: Dostęp do obiektu radio jest WYŁĄCZNIE z tego zadania.
 *  Brak problemów z współbieżnością SPI.
 * =========================================================================== */
void taskNrf(void *param) {
  Serial.println("[NRF] Zadanie radiowe uruchomione");

  while (true) {
    // --- TX: Sprawdź czy silnik gry ma pakiet do wysłania ---
    MasterPacket txPkt;
    if (xQueueReceive(xQueueNrfTx, &txPkt, 0) == pdTRUE) {
      radio.stopListening();  // Przełącz na tryb TX

      // Powtórz transmisję 2 razy dla niezawodności (brak ACK)
      for (uint8_t attempt = 0; attempt < 2; attempt++) {
        radio.write(&txPkt, sizeof(MasterPacket));
        delayMicroseconds(300);  // Krótka przerwa między powtórzeniami
      }

      radio.startListening();  // Powrót do trybu RX

      Serial.printf("[NRF] TX → ID:%d CMD:%d COL:0x%02X T:%dms\n",
                     txPkt.targetId, txPkt.cmdId, txPkt.color, txPkt.onTime);
    }

    // --- RX: Sprawdź czy przyszły dane od Slave'ów ---
    if (radio.available()) {
      SlavePacket rxPkt;
      radio.read(&rxPkt, sizeof(SlavePacket));

      // Przekaż zdarzenie do silnika gry
      xQueueSend(xQueueGameEvents, &rxPkt, 0);

      Serial.printf("[NRF] RX ← ID:%d EVT:%d RT:%dms\n",
                     rxPkt.slaveId, rxPkt.eventId, rxPkt.reactionTime);
    }

    vTaskDelay(pdMS_TO_TICKS(1));  // 1ms — zapobiega zagłodzeniu CPU
  }
}

/* ===========================================================================
 *  SEKCJA 12: ZADANIE FreeRTOS — LOKALNY HANDLER PODA (Master jako Pod ID=1)
 *
 *  WIRTUALIZACJA MASTERA — kluczowy element architektury (doc 02):
 *  
 *  To zadanie symuluje zachowanie zdalnego Slave'a, ale lokalnie.
 *  Odbiera pakiety MasterPacket z kolejki xQueueLocalCmd (ten sam format
 *  co pakiety wysyłane przez NRF24 do Slave'ów!) i steruje fizycznym
 *  LED + przyciskiem Mastera.
 *  
 *  Generuje zdarzenia SlavePacket do kolejki xQueueGameEvents —
 *  identyczne z tymi, które wysyłają zdalne Slave'owie.
 *  Dzięki temu silnik gry traktuje Mastera identycznie jak każdy inny pod.
 *
 *  Stany:
 *  - ledActive == false: Oczekiwanie na komendę
 *  - ledActive == true:  LED włączony, pomiar reakcji w toku
 *    → przycisk wciśnięty: generuj EVT_HIT z czasem reakcji
 *    → timeout: generuj EVT_MISS
 * =========================================================================== */
void taskLocalPod(void *param) {
  Serial.println("[LOCAL] Handler poda Mastera (ID=1) uruchomiony");

  bool          ledActive    = false;
  unsigned long lightStartMs = 0;
  uint16_t      currentOnTime = 0;

  while (true) {
    // Sprawdź kolejkę komend (timeout 1ms dla responsywności)
    MasterPacket pkt;
    if (xQueueReceive(xQueueLocalCmd, &pkt, pdMS_TO_TICKS(1)) == pdTRUE) {

      switch (pkt.cmdId) {

        case CMD_PING: {
          // Migaj białym 3 razy — potwierdzenie obecności
          for (int i = 0; i < 3; i++) {
            setLed(0x07);  // Biały (R+G+B = 7)
            vTaskDelay(pdMS_TO_TICKS(200));
            setLed(0x00);
            vTaskDelay(pdMS_TO_TICKS(200));
          }
          break;
        }

        case CMD_LIGHT: {
          // Zapal LED z określonym kolorem, rozpocznij timer reakcji
          setLed(pkt.color);
          lightStartMs  = millis();
          currentOnTime = pkt.onTime;
          ledActive     = true;
          masterSwitchPressed = false;  // Wyczyść starą flagę
          Serial.printf("[LOCAL] LED ON kolor=0x%02X timeout=%dms\n",
                        pkt.color, currentOnTime);
          break;
        }

        case CMD_OFF: {
          // Natychmiastowe wyłączenie LED, anuluj pomiar
          setLed(0x00);
          ledActive = false;
          break;
        }
      }
    }

    // Obsługa aktywnego stanu LED: przycisk lub timeout
    if (ledActive) {

      if (masterSwitchPressed) {
        // ═══ HIT: Przycisk wciśnięty podczas świecenia LED ═══
        uint16_t reaction = (uint16_t)(millis() - lightStartMs);

        // Wygeneruj zdarzenie SlavePacket — IDENTYCZNE z tym co wysyła zdalny Slave
        SlavePacket evt;
        evt.eventId      = EVT_HIT;
        evt.slaveId      = MASTER_ID;  // Zawsze ID=1
        evt.reactionTime = reaction;
        xQueueSend(xQueueGameEvents, &evt, pdMS_TO_TICKS(10));

        setLed(0x00);
        ledActive           = false;
        masterSwitchPressed = false;
        Serial.printf("[LOCAL] HIT reakcja=%dms\n", reaction);
      }
      else if (currentOnTime > 0 && (millis() - lightStartMs) >= currentOnTime) {
        // ═══ MISS: Upłynął czas bez reakcji ═══
        SlavePacket evt;
        evt.eventId      = EVT_MISS;
        evt.slaveId      = MASTER_ID;
        evt.reactionTime = currentOnTime;
        xQueueSend(xQueueGameEvents, &evt, pdMS_TO_TICKS(10));

        setLed(0x00);
        ledActive = false;
        Serial.printf("[LOCAL] MISS timeout=%dms\n", currentOnTime);
      }
      // UWAGA: Jeśli currentOnTime == 0 → pod czeka w nieskończoność
      // na wciśnięcie przycisku (tryb Tug of War / Sequence input)
    }
  }
}

/* ===========================================================================
 *  SEKCJA 13: SILNIK GRY — IMPLEMENTACJE TRYBÓW
 * =========================================================================== */

/**
 * Sprawdź czy aplikacja wysłała komendę STOP (nieblokująco).
 * Zwraca true jeśli otrzymano CMD_STOP — gra powinna natychmiast się zakończyć.
 */
bool checkStopRequest() {
  GameSchema cmd;
  if (xQueueReceive(xQueueBleRx, &cmd, 0) == pdTRUE) {
    if (cmd.cmdId == BLE_CMD_STOP) return true;
    // Jeśli to nie STOP, odrzuć (nie startuj nowej gry w trakcie trwającej)
  }
  return false;
}

/**
 * Sprawdź czy spełnione są warunki zakończenia gry (limit czasu lub punktów).
 */
bool checkGameLimits(unsigned long gameStartMs) {
  // Limit czasu
  if (gameTimeLim > 0) {
    unsigned long elapsedMs = millis() - gameStartMs;
    if (elapsedMs >= ((unsigned long)gameTimeLim * 1000UL)) return true;
  }
  // Limit punktów (którykolwiek gracz osiąga limit → koniec gry)
  if (gameScoreLim > 0) {
    if (score1 >= (int16_t)gameScoreLim) return true;
    if (isMultiplayer(gameColors) && score2 >= (int16_t)gameScoreLim) return true;
  }
  return false;
}

/* ---------------------------------------------------------------------------
 *  TRYB 1: RANDOM STRIKE
 *  
 *  Pody zapalają się losowo, gracz(e) muszą je trafić jak najszybciej.
 *  Obsługuje: singleplayer, multiplayer (kolory), multi-light (wiele na raz).
 *  
 *  Przepływ (single-light):
 *    losowy delay → zapal losowy pod → czekaj na HIT/MISS → powtórz
 *  
 *  Przepływ (multi-light, FLAG_MULTI_LIGHT):
 *    losowy delay → zapal losowy pod (nie czekaj na event) → powtórz
 *    eventy przetwarzane asynchronicznie
 * --------------------------------------------------------------------------- */
void runRandomStrike() {
  Serial.println("[GRA] Tryb: Random Strike");
  unsigned long gameStartMs = millis();

  bool multiLight   = (gameFlags & FLAG_MULTI_LIGHT) != 0;
  bool penalizeMiss = (gameFlags & FLAG_MISS_PENALTY) != 0;
  bool mp           = isMultiplayer(gameColors);

  // Stan dla trybu single-light (jeden pod na raz)
  bool          waitingForEvent = false;
  uint8_t       currentLitPod   = 0;
  unsigned long lastCmdTime     = 0;  // Dla safety timeout

  // Zaplanuj czas pierwszego zapalenia
  unsigned long nextLightTime = millis() + hwRandom(gameDelMin, gameDelMax);

  // Tablica statusu podów (multi-light: zapobiega podwójnemu zapaleniu tego samego)
  bool podIsLit[17] = {false};  // Indeks 0-16, używamy 1-16

  while (true) {
    // ——— Sprawdź warunki zakończenia ———
    if (checkStopRequest()) break;
    if (checkGameLimits(gameStartMs)) break;

    // ——— Przetwórz zdarzenia od podów (nieblokująco) ———
    SlavePacket evt;
    while (xQueueReceive(xQueueGameEvents, &evt, 0) == pdTRUE) {

      if (evt.eventId == EVT_HIT) {
        totalHits++;
        podIsLit[evt.slaveId] = false;

        if (mp) {
          // Multiplayer: punkt dla gracza, którego kolor miał pod
          uint8_t hitColor = podAssignedColor[evt.slaveId];
          if (hitColor == getP1Color(gameColors)) {
            score1++;
          } else {
            score2++;
          }
        } else {
          score1++;
        }

        sendBleNotify(BLE_HIT, evt.slaveId, evt.reactionTime);

        if (!multiLight) {
          waitingForEvent = false;
          nextLightTime = millis() + hwRandom(gameDelMin, gameDelMax);
        }
      }
      else if (evt.eventId == EVT_MISS) {
        totalMisses++;
        podIsLit[evt.slaveId] = false;

        if (penalizeMiss) {
          if (mp) {
            uint8_t missColor = podAssignedColor[evt.slaveId];
            if (missColor == getP1Color(gameColors)) {
              score1--;
            } else {
              score2--;
            }
          } else {
            score1--;
          }
        }

        sendBleNotify(BLE_MISS, evt.slaveId, 0);

        if (!multiLight) {
          waitingForEvent = false;
          nextLightTime = millis() + hwRandom(gameDelMin, gameDelMax);
        }
      }
    }

    // ——— Safety timeout (single-light) ———
    // Jeśli pod nie odpowiedział w ciągu timeout + 2s, wymuś MISS
    // Zabezpieczenie przed zawieszeniem gry przy zgubionym pakiecie NRF24
    if (!multiLight && waitingForEvent) {
      if (millis() - lastCmdTime > (unsigned long)gameTimeout + 2000UL) {
        totalMisses++;
        podIsLit[currentLitPod] = false;
        sendBleNotify(BLE_MISS, currentLitPod, 0);
        waitingForEvent = false;
        nextLightTime = millis() + hwRandom(gameDelMin, gameDelMax);
        Serial.printf("[GRA] Safety timeout dla poda %d\n", currentLitPod);
      }
    }

    // ——— Zapal nowy pod gdy nadszedł czas ———
    bool canLight = multiLight ? true : !waitingForEvent;

    if (canLight && millis() >= nextLightTime) {
      uint8_t pod = 0;

      if (multiLight) {
        // Znajdź niezapalony pod (zapobiega podwójnemu zapaleniu)
        uint8_t unlit[16];
        uint8_t numUnlit = 0;
        for (uint8_t i = 0; i < numActivePods; i++) {
          if (!podIsLit[activePods[i]]) {
            unlit[numUnlit++] = activePods[i];
          }
        }
        if (numUnlit > 0) {
          pod = unlit[hwRandom(0, numUnlit - 1)];
        }
        // Jeśli wszystkie pody zapalone → pomiń ten cykl
      } else {
        pod = pickRandomPod();
      }

      if (pod > 0) {
        // Wybierz kolor
        uint8_t color;
        if (mp) {
          // Multiplayer: losowo kolor Gracza 1 lub Gracza 2
          color = (hwRandom(0, 1) == 0) ? getP1Color(gameColors)
                                        : getP2Color(gameColors);
        } else {
          color = gameColors;  // Singleplayer: stały kolor
        }

        podAssignedColor[pod] = color;
        podIsLit[pod]         = true;
        sendToPod(pod, CMD_LIGHT, color, gameTimeout);

        if (!multiLight) {
          waitingForEvent = true;
          currentLitPod   = pod;
          lastCmdTime     = millis();
        }

        nextLightTime = millis() + hwRandom(gameDelMin, gameDelMax);
      }
    }

    vTaskDelay(pdMS_TO_TICKS(5));  // 5ms pętla
  }
}

/* ---------------------------------------------------------------------------
 *  TRYB 2: SEQUENCE (Simon Says / Pamięć Absolutna)
 *
 *  Master wyświetla rosnącą sekwencję zapalanych podów.
 *  Gracz musi odtworzyć sekwencję z pamięci w prawidłowej kolejności.
 *  Błąd (zły pod lub timeout) → natychmiastowy Game Over.
 *
 *  Przepływ rundy:
 *    1. Dodaj losowy pod do sekwencji
 *    2. FAZA POKAZU: Zapalaj pody jeden po drugim z sekwencji
 *    3. FAZA ODTWARZANIA: Zapal wszystkie pody, czekaj na trafienia w kolejności
 *    4. Jeśli poprawne → score++, przejdź do kroku 1 z dłuższą sekwencją
 *
 *  UWAGA do fazy odtwarzania:
 *  Wszystkie aktywne pody są zapalone (timeout=0 = czekaj w nieskończoność).
 *  Gracz musi pamiętać KOLEJNOŚĆ, nie które pody — wszystkie są widoczne.
 * --------------------------------------------------------------------------- */
void runSequence() {
  Serial.println("[GRA] Tryb: Sequence (Simon Says)");

  uint8_t sequence[256];  // Sekwencja ID podów (max 256 elementów)
  uint8_t seqLen = 0;     // Aktualna długość sekwencji
  uint8_t gameColor = gameColors & 0x07;  // Kolor singleplayer

  while (true) {
    if (checkStopRequest()) break;

    // ═══ Dodaj nowy losowy element do sekwencji ═══
    sequence[seqLen] = pickRandomPod();
    seqLen++;
    Serial.printf("[GRA] Sekwencja runda %d\n", seqLen);

    // ═══════════════════════════════════════════
    // FAZA POKAZU: Wyświetl sekwencję graczowi
    // ═══════════════════════════════════════════
    vTaskDelay(pdMS_TO_TICKS(600));  // Pauza przed pokazem

    for (uint8_t i = 0; i < seqLen; i++) {
      if (checkStopRequest()) return;

      // Zapal pod z kolorem gry i skonfigurowanym timeoutem
      sendToPod(sequence[i], CMD_LIGHT, gameColor, gameTimeout);

      // Czekaj aż pod zgaśnie (event HIT lub MISS = pod się wyłączył)
      bool resolved = false;
      unsigned long showStart = millis();
      while (!resolved) {
        if (checkStopRequest()) return;

        SlavePacket evt;
        if (xQueueReceive(xQueueGameEvents, &evt, pdMS_TO_TICKS(10)) == pdTRUE) {
          if (evt.slaveId == sequence[i]) {
            resolved = true;
            // W fazie pokazu ignorujemy typ eventu — liczy się że pod zgasł
          }
        }

        // Safety timeout dla fazy pokazu (nie powinna się zawieszać)
        if (millis() - showStart > (unsigned long)gameTimeout + 2000UL) {
          resolved = true;
        }
      }

      // Przerwa między elementami sekwencji
      vTaskDelay(pdMS_TO_TICKS(gameDelMin));
    }

    // ═══════════════════════════════════════════
    // FAZA ODTWARZANIA: Gracz odtwarza sekwencję
    // ═══════════════════════════════════════════
    vTaskDelay(pdMS_TO_TICKS(400));  // Krótka pauza przed wejściem gracza

    // Zapal WSZYSTKIE aktywne pody (timeout=0 → czekaj w nieskończoność)
    // Gracz musi uderzać w pody w zapamiętanej kolejności
    for (uint8_t i = 0; i < numActivePods; i++) {
      sendToPod(activePods[i], CMD_LIGHT, gameColor, 0);
    }

    // Weryfikuj kolejność trafień
    uint8_t expectedIdx = 0;
    bool    inputOk     = true;

    while (expectedIdx < seqLen) {
      if (checkStopRequest()) {
        allPodsOff();
        return;
      }

      SlavePacket evt;
      if (xQueueReceive(xQueueGameEvents, &evt, pdMS_TO_TICKS(10)) == pdTRUE) {

        if (evt.eventId == EVT_HIT) {
          if (evt.slaveId == sequence[expectedIdx]) {
            // Poprawny pod w poprawnej kolejności!
            expectedIdx++;
            totalHits++;
            sendBleNotify(BLE_HIT, evt.slaveId, evt.reactionTime);
          } else {
            // Zły pod → Game Over
            Serial.printf("[GRA] Sekwencja BŁĄD: oczekiwano pod %d, dostano %d\n",
                          sequence[expectedIdx], evt.slaveId);
            sendBleNotify(BLE_MISS, evt.slaveId, 0);
            inputOk = false;
            break;
          }
        }
        else if (evt.eventId == EVT_MISS) {
          // Timeout poda — nie powinno wystąpić przy timeout=0, ale bezpiecznik
          sendBleNotify(BLE_MISS, evt.slaveId, 0);
          inputOk = false;
          break;
        }
      }
    }

    // Wyłącz wszystkie pody po fazie odtwarzania
    allPodsOff();
    vTaskDelay(pdMS_TO_TICKS(100));  // Daj czas na propagację komendy OFF
    flushEventQueue();  // Odrzuć resztkowe eventy

    if (!inputOk) {
      // Sekwencja przerwana — koniec gry
      return;
    }

    // Runda ukończona poprawnie!
    score1++;
    Serial.printf("[GRA] Sekwencja runda %d ZALICZONA, wynik=%d\n", seqLen, score1);

    // Zabezpieczenie przed nieskończonym wzrostem sekwencji
    if (seqLen >= 250) return;
  }
}

/* ---------------------------------------------------------------------------
 *  TRYB 3: TUG OF WAR (Przeciąganie Liny)
 *
 *  Pody ułożone w linii. Kursor (świecący pod) zaczyna na środku.
 *  Gracze na zmianę uderzają — każde trafienie przesuwa kursor
 *  o jedną pozycję w stronę bazy przeciwnika.
 *  Gra kończy się gdy kursor dotrze do któregokolwiek krańca linii.
 *
 *  Mechanika turowa:
 *  - Tura Gracza 1: pod świeci kolorem G1 → HIT przesuwa kursor w prawo (+)
 *  - Tura Gracza 2: pod świeci kolorem G2 → HIT przesuwa kursor w lewo (-)
 *  - Naprzemienność tur tworzy efekt "przeciągania"
 *
 *  Wymaga minimum 3 podów w linii (doc 05).
 * --------------------------------------------------------------------------- */
void runTugOfWar() {
  Serial.println("[GRA] Tryb: Tug of War (Przeciąganie Liny)");

  // activePods[] jest już posortowane rosnąco (z decodePodsMask)
  if (numActivePods < 3) {
    Serial.println("[GRA] Tug of War wymaga minimum 3 podów!");
    return;
  }

  int8_t  cursorPos = numActivePods / 2;  // Start na środku linii
  uint8_t colorP1   = getP1Color(gameColors);
  uint8_t colorP2   = getP2Color(gameColors);
  bool    p1Turn    = true;  // Gracz 1 zaczyna

  Serial.printf("[GRA] TugOfWar: %d podów, start na pozycji %d (pod ID %d)\n",
                numActivePods, cursorPos, activePods[cursorPos]);

  while (true) {
    if (checkStopRequest()) {
      allPodsOff();
      return;
    }

    // Zapal pod na pozycji kursora kolorem aktualnego gracza
    uint8_t currentColor = p1Turn ? colorP1 : colorP2;
    uint8_t currentPod   = activePods[cursorPos];

    // timeout=0 → czekaj w nieskończoność na uderzenie (doc 05)
    sendToPod(currentPod, CMD_LIGHT, currentColor, 0);

    // Czekaj na trafienie zapalnonego poda
    bool gotHit = false;
    while (!gotHit) {
      if (checkStopRequest()) {
        allPodsOff();
        return;
      }

      SlavePacket evt;
      if (xQueueReceive(xQueueGameEvents, &evt, pdMS_TO_TICKS(10)) == pdTRUE) {
        if (evt.eventId == EVT_HIT && evt.slaveId == currentPod) {
          gotHit = true;
          totalHits++;
          sendBleNotify(BLE_HIT, evt.slaveId, evt.reactionTime);

          // Przesuń kursor w kierunku bazy przeciwnika
          if (p1Turn) {
            cursorPos++;  // G1 popycha w prawo (ku bazie G2, wyższe ID)
            score1++;
          } else {
            cursorPos--;  // G2 popycha w lewo (ku bazie G1, niższe ID)
            score2++;
          }

          // Zmień turę
          p1Turn = !p1Turn;

          // Sprawdź czy kursor dotarł do krańca linii → Game Over
          if (cursorPos < 0 || cursorPos >= (int8_t)numActivePods) {
            Serial.printf("[GRA] Tug of War ZWYCIĘZCA: Gracz %d\n",
                          (cursorPos < 0) ? 2 : 1);
            return;
          }
        }
        // Ignoruj eventy od innych podów (nie powinny występować)
      }
    }

    // Krótka pauza między turami dla czytelności wizualnej
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

/* ===========================================================================
 *  SEKCJA 14: ZADANIE FreeRTOS — SILNIK GRY (Główna Maszyna Stanów)
 *
 *  Najważniejsze zadanie aplikacji. Orkiestruje cały cykl życia gry:
 *    IDLE → (BLE CMD 0x11) → RUNNING → (limit/stop) → GAME_OVER → IDLE
 *
 *  W stanie IDLE blokuje się na kolejce BLE, czekając na komendę z aplikacji.
 *  W stanie RUNNING deleguje wykonanie do odpowiedniej funkcji trybu gry.
 *  Po zakończeniu gry wysyła notyfikację Game Over i wraca do IDLE.
 * =========================================================================== */
void taskGameEngine(void *param) {
  Serial.println("[ENGINE] Silnik gry uruchomiony");

  while (true) {
    // ═══════════════════════════════════════════
    // STAN: IDLE — Oczekiwanie na komendę BLE
    // ═══════════════════════════════════════════
    Serial.println("[ENGINE] Stan: IDLE, oczekuję na komendę BLE...");
    gameState = STATE_IDLE;

    GameSchema schema;
    // Blokuj do momentu otrzymania komendy z aplikacji
    if (xQueueReceive(xQueueBleRx, &schema, portMAX_DELAY) != pdTRUE) continue;

    Serial.printf("[ENGINE] Odebrano CMD=0x%02X MODE=%d\n", schema.cmdId, schema.mode);

    // --- Obsługa komendy PING (0x10) ---
    if (schema.cmdId == BLE_CMD_PING) {
      decodePodsMask(schema.pods);
      Serial.printf("[ENGINE] Ping %d podów\n", numActivePods);

      // Wyślij ping do każdego aktywnego poda indywidualnie
      // (nie broadcast, bo chcemy pingować tylko wybrane pody)
      for (uint8_t i = 0; i < numActivePods; i++) {
        sendToPod(activePods[i], CMD_PING, 0x07, 0);  // Biały kolor dla pinga
        vTaskDelay(pdMS_TO_TICKS(50));  // Rozłóż w czasie — unikaj zatorów NRF
      }
      continue;  // Powrót do IDLE
    }

    // --- Obsługa komendy STOP (0x12) w stanie IDLE ---
    if (schema.cmdId == BLE_CMD_STOP) {
      allPodsOff();  // Na wszelki wypadek zgaś wszystko
      continue;
    }

    // --- Obsługa komendy START (0x11) ---
    if (schema.cmdId != BLE_CMD_START) continue;  // Nieznana komenda

    // ═══════════════════════════════════════════
    // Parsowanie i inicjalizacja parametrów gry
    // ═══════════════════════════════════════════
    gameMode     = schema.mode;
    gamePodsMask = schema.pods;
    gameTimeLim  = schema.timeLim;
    gameScoreLim = schema.scoreLim;
    gameTimeout  = schema.timeout;
    gameDelMin   = schema.delMin;
    gameDelMax   = schema.delMax;
    gameColors   = schema.colors;
    gameFlags    = schema.flags;

    decodePodsMask(gamePodsMask);

    // Resetuj wyniki i liczniki
    score1      = 0;
    score2      = 0;
    totalHits   = 0;
    totalMisses = 0;
    memset(podAssignedColor, 0, sizeof(podAssignedColor));

    // Opróżnij kolejkę z resztek poprzedniej gry
    flushEventQueue();

    Serial.printf("[ENGINE] START: MODE=%d, Podów=%d, TimeLim=%ds, ScoreLim=%d, Timeout=%dms\n",
                  gameMode, numActivePods, gameTimeLim, gameScoreLim, gameTimeout);
    Serial.printf("[ENGINE]        DelMin=%dms, DelMax=%dms, Colors=0x%02X, Flags=0x%02X\n",
                  gameDelMin, gameDelMax, gameColors, gameFlags);

    // ═══════════════════════════════════════════
    // STAN: RUNNING — Wykonanie trybu gry
    // ═══════════════════════════════════════════
    gameState = STATE_RUNNING;

    switch (gameMode) {
      case MODE_RANDOM:   runRandomStrike(); break;
      case MODE_SEQUENCE: runSequence();     break;
      case MODE_TUG:      runTugOfWar();     break;
      default:
        Serial.printf("[ENGINE] Nieznany tryb gry: %d\n", gameMode);
        break;
    }

    // ═══════════════════════════════════════════
    // STAN: GAME OVER — Sprzątanie i notyfikacja
    // ═══════════════════════════════════════════
    gameState = STATE_GAME_OVER;
    Serial.printf("[ENGINE] Game Over! W1=%d, W2=%d, Trafienia=%d, Pudła=%d\n",
                  score1, score2, totalHits, totalMisses);

    allPodsOff();
    vTaskDelay(pdMS_TO_TICKS(100));  // Czas na propagację komend OFF
    flushEventQueue();

    sendGameOverNotify();

    // Pętla wraca do stanu IDLE
  }
}

/* ===========================================================================
 *  SEKCJA 15: setup() — INICJALIZACJA SYSTEMU
 * =========================================================================== */
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n╔══════════════════════════════╗");
  Serial.println("║   PodTrainer Master v1.0     ║");
  Serial.println("║   ESP32-C3 + NRF24 + BLE     ║");
  Serial.println("╚══════════════════════════════╝\n");

  // --- Konfiguracja GPIO ---
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  pinMode(PIN_SWITCH, INPUT_PULLUP);

  setLed(0x00);  // Wyłącz LED na starcie

  // Podłącz przerwanie przycisku (zbocze opadające = wciśnięcie → LOW)
  // Debouncing sprzętowy — ISR wyzwala się raz na wciśnięcie
  attachInterrupt(digitalPinToInterrupt(PIN_SWITCH), onSwitchPress, FALLING);

  // --- Inicjalizacja NRF24L01 ---
  Serial.println("[INIT] Konfiguracja NRF24L01...");

  // Inicjalizacja SPI z niestandardowymi pinami ESP32-C3
  // SS=-1: SPI nie zarządza Chip Select (robi to biblioteka RF24)
  SPI.begin(PIN_NRF_SCK, PIN_NRF_MISO, PIN_NRF_MOSI, -1);

  if (!radio.begin()) {
    Serial.println("[INIT] BŁĄD: NRF24L01 nie znaleziony! Sprawdź połączenia.");
    // Szybkie miganie czerwoną LED — sygnalizacja błędu
    while (true) {
      setLed(0x01); delay(100);
      setLed(0x00); delay(100);
    }
  }

  radio.setChannel(NRF_CHANNEL);
  radio.setPALevel(RF24_PA_MAX);     // Maksymalna moc nadawania
  radio.setDataRate(RF24_1MBPS);     // 1 Mbps — dobry balans zasięg/szybkość
  radio.setAutoAck(false);           // Brak ACK — fire & forget dla niskiego opóźnienia
  radio.enableDynamicPayloads();     // Obsługa różnych rozmiarów pakietów (4B i 5B)

  radio.openWritingPipe(ADDR_TO_SLAVES);       // TX: Master → Slave'y
  radio.openReadingPipe(1, ADDR_TO_MASTER);    // RX: Slave'y → Master
  radio.startListening();                       // Domyślny tryb: nasłuch

  Serial.printf("[INIT] NRF24 OK, kanał=%d\n", NRF_CHANNEL);

  // --- Inicjalizacja BLE ---
  Serial.println("[INIT] Konfiguracja BLE...");
  BLEDevice::init("PodTrainer");

  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());

  BLEService *pService = pServer->createService(SERVICE_UUID);

  // Charakterystyka TX (Master → App): Notify
  pTxCharacteristic = pService->createCharacteristic(
    TX_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  pTxCharacteristic->addDescriptor(new BLE2902());

  // Charakterystyka RX (App → Master): Write
  BLECharacteristic *pRxCharacteristic = pService->createCharacteristic(
    RX_UUID, BLECharacteristic::PROPERTY_WRITE);
  pRxCharacteristic->setCallbacks(new RxCallbacks());

  pService->start();

  // Uruchom advertising BLE
  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  pAdvertising->setMinPreferred(0x06);  // Zasugeruj szybki interwał połączenia
  BLEDevice::startAdvertising();

  Serial.println("[INIT] BLE advertising uruchomiony jako 'PodTrainer'");

  // --- Tworzenie kolejek FreeRTOS ---
  xQueueBleRx      = xQueueCreate(4,  sizeof(GameSchema));    // Komendy BLE
  xQueueNrfTx      = xQueueCreate(16, sizeof(MasterPacket));  // Bufor TX NRF24
  xQueueGameEvents = xQueueCreate(16, sizeof(SlavePacket));    // Zdarzenia od podów
  xQueueLocalCmd   = xQueueCreate(4,  sizeof(MasterPacket));   // Komendy do lokalnego poda

  if (!xQueueBleRx || !xQueueNrfTx || !xQueueGameEvents || !xQueueLocalCmd) {
    Serial.println("[INIT] BŁĄD: Nie udało się utworzyć kolejek FreeRTOS!");
    while (true) { delay(1000); }
  }

  // --- Tworzenie zadań FreeRTOS ---
  // ESP32-C3 ma JEDNO rdzenie (RISC-V) — wszystkie zadania współdzielą CPU.
  // Używamy xTaskCreate (nie xTaskCreatePinnedToCore).
  //
  // Priorytety:
  //   taskNrf (2)      — wysoki, responsywna komunikacja radiowa
  //   taskLocalPod (2) — wysoki, reakcja na przycisk w czasie rzeczywistym
  //   taskGameEngine (1) — średni, orkiestracja logiki gry
  xTaskCreate(taskNrf,        "NRF",    2048, nullptr, 2, &hTaskNrf);
  xTaskCreate(taskLocalPod,   "LOCAL",  2048, nullptr, 2, &hTaskLocalPod);
  xTaskCreate(taskGameEngine, "ENGINE", 4096, nullptr, 1, &hTaskGameEngine);

  Serial.println("[INIT] Zadania FreeRTOS utworzone");
  Serial.println("[INIT] ═══ Inicjalizacja Mastera zakończona ═══\n");

  // Wizualne potwierdzenie: krótki zielony błysk
  setLed(0x02);
  delay(300);
  setLed(0x00);
}

/* ===========================================================================
 *  SEKCJA 16: loop() — CELOWO PUSTA
 *
 *  Cała praca odbywa się w zadaniach FreeRTOS.
 *  Pętla loop() działa jako zadanie o niskim priorytecie — zawieszamy ją
 *  na stałe, oddając CPU innym zadaniom.
 * =========================================================================== */
void loop() {
  vTaskDelay(portMAX_DELAY);  // Zawieś na zawsze — nigdy nie obudzi się
}
