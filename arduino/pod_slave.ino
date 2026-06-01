/*******************************************************************************
 * PodTrainer - SLAVE Firmware (pod_slave.ino)
 * Target: ESP32-C3 (Arduino Core)
 *
 * Urządzenie podrzędne systemu PodTrainer (Slave, ID: 2-16).
 * - WiFi i BLE WYŁĄCZONE (oszczędność energii, doc 01)
 * - Komunikacja WYŁĄCZNIE przez NRF24L01 z Masterem
 * - Rozproszone mierzenie czasu reakcji (doc 02):
 *   Master wysyła komendę "Zapal" → Slave uruchamia timer (millis) →
 *   Po wciśnięciu przycisku Slave zatrzymuje timer i odsyła gotowy wynik
 * - Prosta maszyna stanów: IDLE → ACTIVE (LED on, czekam na przycisk) → IDLE
 *
 * ╔═══════════════════════════════════════════════════════════════════════╗
 * ║  WAŻNE: ZMIEŃ SLAVE_ID PRZED FLASHOWANIEM KAŻDEGO URZĄDZENIA!       ║
 * ║  Każdy Slave musi mieć unikalne ID z zakresu 2-16.                  ║
 * ╚═══════════════════════════════════════════════════════════════════════╝
 *
 * Autor: PodTrainer Firmware Generator
 * Wersja: 1.0
 ******************************************************************************/

#include <SPI.h>
#include <RF24.h>
#include <nRF24L01.h>
#include <WiFi.h>    // Tylko dla WiFi.mode(WIFI_OFF)

/* ===========================================================================
 *  IDENTYFIKATOR SLAVE'A — ZMIEŃ PRZED KAŻDYM FLASHEM!
 *  Prawidłowy zakres: 2-16 (Master ma zawsze ID = 1)
 *  Identyfikatory są wgrane na stałe (hardcoded), brak dynamicznego parowania.
 * =========================================================================== */
#define SLAVE_ID  2

/* ===========================================================================
 *  SEKCJA 1: DEFINICJE PINÓW
 *  Identyczna konfiguracja sprzętowa jak Master (doc 01).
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
 *  Adresy i kanał MUSZĄ być identyczne jak w Masterze!
 * =========================================================================== */
#define NRF_CHANNEL   108  // Kanał RF — musi pasować do Mastera

// Adres odbioru: na tym adresie Master nadaje komendy do Slave'ów
const uint8_t ADDR_FROM_MASTER[5] = {0xF0, 0xF0, 0xF0, 0xF0, 0xA1};

// Adres nadawania: na ten adres Slave wysyła odpowiedzi do Mastera
const uint8_t ADDR_TO_MASTER[5]   = {0xF0, 0xF0, 0xF0, 0xF0, 0xB1};

RF24 radio(PIN_NRF_CE, PIN_NRF_CSN);

/* ===========================================================================
 *  SEKCJA 3: STAŁE PROTOKOŁU
 *  Muszą być zgodne z definicjami w pod_master.ino (doc 02).
 * =========================================================================== */

// Komendy Mastera (CMD_ID)
#define CMD_PING    10   // Identyfikacja — Slave miga potwierdzenie
#define CMD_LIGHT   11   // Zapal LED — rozpocznij pomiar reakcji
#define CMD_OFF     12   // Zgaś LED natychmiast

// Zdarzenia Slave'a (EVENT_ID)
#define EVT_HIT     21   // Trafienie — przycisk wciśnięty w czasie
#define EVT_MISS    22   // Pudło — upłynął timeout bez reakcji

/* ===========================================================================
 *  SEKCJA 4: STRUKTURY DANYCH (packed)
 *  Układ bajtów IDENTYCZNY jak w Masterze — kluczowe dla poprawnej
 *  deserializacji pakietów NRF24.
 * =========================================================================== */

/**
 * Pakiet Master → Slave (5 bajtów, doc 02)
 * Bajt 0: CMD_ID    — komenda (10/11/12)
 * Bajt 1: TARGET_ID — cel: 0=broadcast, 2-16=konkretny Slave
 * Bajt 2: COLOR     — maska bitowa RGB (bit0=R, bit1=G, bit2=B)
 * Bajty 3-4: ON_TIME — czas auto-wyłączenia w ms (little-endian)
 */
struct __attribute__((packed)) MasterPacket {
  uint8_t  cmdId;
  uint8_t  targetId;
  uint8_t  color;
  uint16_t onTime;
};

/**
 * Pakiet Slave → Master (4 bajty, doc 02)
 * Bajt 0: EVENT_ID      — zdarzenie (21=HIT, 22=MISS)
 * Bajt 1: SLAVE_ID      — ID tego urządzenia
 * Bajty 2-3: REACTION   — czas reakcji w ms (little-endian)
 */
struct __attribute__((packed)) SlavePacket {
  uint8_t  eventId;
  uint8_t  slaveId;
  uint16_t reactionTime;
};

/* ===========================================================================
 *  SEKCJA 5: STAN MASZYNY STANÓW SLAVE'A
 * =========================================================================== */

/** Stany Slave'a — prosty automat dwustanowy. */
enum SlaveState {
  IDLE,    // Oczekiwanie na komendę, LED wyłączony
  ACTIVE   // LED zapalony, pomiar reakcji w toku
};

volatile SlaveState slaveState = IDLE;

unsigned long lightStartMs = 0;    // Moment zapalenia LED (millis)
uint16_t      currentOnTime = 0;   // Aktualny timeout w ms (0 = czekaj w nieskończoność)

/* ===========================================================================
 *  SEKCJA 6: FUNKCJE POMOCNICZE
 * =========================================================================== */

/**
 * Ustaw stan diody RGB na podstawie 3-bitowej maski koloru.
 * Bit 0 = Czerwony (GPIO5), Bit 1 = Zielony (GPIO9), Bit 2 = Niebieski (GPIO10).
 * Stan HIGH = dioda włączona (zgodnie ze specyfikacją sprzętu, doc 01).
 *
 * Mapowanie kolorów (doc 05):
 *   0=Wyłączony, 1=Czerwony, 2=Zielony, 3=Żółty(R+G),
 *   4=Niebieski, 5=Magenta(R+B), 6=Cyjan(G+B), 7=Biały(R+G+B)
 *
 * Operacje bitowe:
 *   (colorMask & 0x01) — izoluje bit 0 (Czerwony)
 *   (colorMask & 0x02) — izoluje bit 1 (Zielony)
 *   (colorMask & 0x04) — izoluje bit 2 (Niebieski)
 */
void setLed(uint8_t colorMask) {
  digitalWrite(PIN_LED_R, (colorMask & 0x01) ? HIGH : LOW);
  digitalWrite(PIN_LED_G, (colorMask & 0x02) ? HIGH : LOW);
  digitalWrite(PIN_LED_B, (colorMask & 0x04) ? HIGH : LOW);
}

/**
 * Wyślij pakiet odpowiedzi do Mastera przez NRF24.
 *
 * Procedura przełączania trybu NRF24:
 *   1. stopListening() — przejście z RX do TX
 *   2. write() — wysłanie pakietu (x3 dla niezawodności, brak ACK)
 *   3. startListening() — powrót do trybu RX
 *
 * Potrójne wysłanie kompensuje brak mechanizmu ACK.
 * Przy 4 bajtach @ 1Mbps transmisja trwa ~32µs, więc 3 próby
 * zajmują łącznie <0.5ms — pomijalne opóźnienie.
 */
void sendResponse(uint8_t eventId, uint16_t reactionTime) {
  SlavePacket pkt;
  pkt.eventId      = eventId;
  pkt.slaveId      = SLAVE_ID;
  pkt.reactionTime = reactionTime;

  radio.stopListening();

  // Wyślij 3 razy dla niezawodności (tryb bez ACK)
  for (uint8_t i = 0; i < 3; i++) {
    radio.write(&pkt, sizeof(SlavePacket));
    delayMicroseconds(400);  // Krótka przerwa między próbami
  }

  radio.startListening();

  Serial.printf("[TX] Wysłano EVT=%d RT=%dms\n", eventId, reactionTime);
}

/**
 * Migaj białą LED 3 razy — potwierdzenie komendy PING.
 * Używane do wizualnej identyfikacji aktywnych podów przez gracza.
 */
void blinkAck() {
  for (int i = 0; i < 3; i++) {
    setLed(0x07);  // Biały (R+G+B = 7)
    delay(200);
    setLed(0x00);
    delay(200);
  }
}

/* ===========================================================================
 *  SEKCJA 7: setup() — INICJALIZACJA SLAVE'A
 * =========================================================================== */
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("╔══════════════════════════════╗");
  Serial.printf( "║   PodTrainer Slave ID=%2d     ║\n", SLAVE_ID);
  Serial.println("║   ESP32-C3 + NRF24           ║");
  Serial.println("╚══════════════════════════════╝");
  Serial.println();

  // --- Walidacja ID ---
  if (SLAVE_ID < 2 || SLAVE_ID > 16) {
    Serial.println("[BŁĄD] Nieprawidłowe SLAVE_ID! Musi być w zakresie 2-16.");
    while (true) { delay(1000); }
  }

  // --- Wyłącz WiFi i BLE (oszczędność energii, doc 01) ---
  // Slave komunikuje się WYŁĄCZNIE przez NRF24L01
  WiFi.mode(WIFI_OFF);
  btStop();
  Serial.println("[INIT] WiFi i BLE wyłączone (oszczędność energii)");

  // --- Konfiguracja GPIO ---
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  pinMode(PIN_SWITCH, INPUT_PULLUP);

  setLed(0x00);  // Wyłącz LED na starcie

  // --- Inicjalizacja NRF24L01 ---
  Serial.println("[INIT] Konfiguracja NRF24L01...");

  // Inicjalizacja SPI z niestandardowymi pinami ESP32-C3
  // SS=-1: biblioteka RF24 samodzielnie zarządza pinem CSN
  SPI.begin(PIN_NRF_SCK, PIN_NRF_MISO, PIN_NRF_MOSI, -1);

  if (!radio.begin()) {
    Serial.println("[INIT] BŁĄD: NRF24L01 nie znaleziony! Sprawdź połączenia.");
    // Szybkie miganie czerwoną LED — sygnalizacja błędu
    while (true) {
      setLed(0x01); delay(100);
      setLed(0x00); delay(100);
    }
  }

  // Konfiguracja radiowa — MUSI pasować do Mastera
  radio.setChannel(NRF_CHANNEL);         // Ten sam kanał co Master
  radio.setPALevel(RF24_PA_MAX);          // Maksymalna moc nadawania
  radio.setDataRate(RF24_1MBPS);          // 1 Mbps
  radio.setAutoAck(false);                // Brak ACK — jak Master
  radio.enableDynamicPayloads();          // Dynamiczne rozmiary payloadów

  // Pipe do nadawania (Slave → Master)
  radio.openWritingPipe(ADDR_TO_MASTER);

  // Pipe do odbioru (Master → ten Slave)
  // Wszystkie Slave'y nasłuchują na tym samym adresie.
  // Filtracja po TARGET_ID odbywa się w software (pętla loop).
  radio.openReadingPipe(1, ADDR_FROM_MASTER);

  // Domyślny tryb: nasłuch (RX)
  radio.startListening();

  Serial.printf("[INIT] NRF24 OK, kanał=%d, nasłuch uruchomiony\n", NRF_CHANNEL);

  // Wizualne potwierdzenie inicjalizacji: krótki zielony błysk
  setLed(0x02);
  delay(300);
  setLed(0x00);

  Serial.println("[INIT] ═══ Inicjalizacja Slave'a zakończona ═══\n");
}

/* ===========================================================================
 *  SEKCJA 8: loop() — GŁÓWNA PĘTLA SLAVE'A
 *
 *  Nieblokująca maszyna stanów:
 *  1. ZAWSZE sprawdza przychodzące pakiety NRF24 (nawet w stanie ACTIVE)
 *  2. W stanie ACTIVE monitoruje przycisk i timeout
 *
 *  Dzięki nieblokującej architekturze nowe komendy (szczególnie CMD_OFF)
 *  są przetwarzane natychmiast, nawet gdy Slave czeka na reakcję gracza.
 *
 *  Brak FreeRTOS — Slave jest prostym urządzeniem bez BLE/WiFi,
 *  więc wystarczy pojedyncza pętla loop().
 *
 *  Schemat przepływu:
 *  ┌──────┐    CMD_LIGHT    ┌────────┐
 *  │ IDLE │ ──────────────→ │ ACTIVE │
 *  │      │ ←────────────── │        │
 *  └──────┘  HIT/MISS/OFF  └────────┘
 * =========================================================================== */
void loop() {

  // ═══════════════════════════════════════════
  // KROK 1: Sprawdź przychodzące pakiety NRF24
  // ═══════════════════════════════════════════
  if (radio.available()) {
    MasterPacket pkt;
    radio.read(&pkt, sizeof(MasterPacket));

    // --- Filtracja pakietów ---
    // Pakiet jest dla nas jeśli:
    //   TARGET_ID == 0 (broadcast do wszystkich Slave'ów)
    //   TARGET_ID == nasz SLAVE_ID
    // W przeciwnym razie ignorujemy (pakiet dla innego Slave'a)
    if (pkt.targetId != 0 && pkt.targetId != SLAVE_ID) {
      return;  // Nie dla nas — pomiń tę iterację
    }

    Serial.printf("[NRF] RX CMD=%d TARGET=%d COLOR=0x%02X TIME=%d\n",
                  pkt.cmdId, pkt.targetId, pkt.color, pkt.onTime);

    switch (pkt.cmdId) {

      case CMD_PING: {
        // ═══ IDENTYFIKACJA: Migaj aby potwierdzić obecność ═══
        // Używane przez aplikację do testowania które pody odpowiadają
        Serial.println("[CMD] PING → Migam białym");
        blinkAck();
        break;
      }

      case CMD_LIGHT: {
        // ═══ ZAPAL LED: Rozpocznij pomiar czasu reakcji ═══
        // To jest kluczowa komenda gry. Slave:
        //   1. Zapala LED z kolorem z pakietu
        //   2. Uruchamia lokalny timer (millis) — ROZPROSZONY POMIAR (doc 02)
        //   3. Przechodzi do stanu ACTIVE
        //   4. Czeka na przycisk (HIT) lub timeout (MISS)
        setLed(pkt.color);
        lightStartMs  = millis();
        currentOnTime = pkt.onTime;  // 0 = czekaj w nieskończoność
        slaveState    = ACTIVE;
        Serial.printf("[CMD] LIGHT → kolor=0x%02X timeout=%dms\n",
                      pkt.color, pkt.onTime);
        break;
      }

      case CMD_OFF: {
        // ═══ WYŁĄCZ LED: Natychmiastowe wyłączenie ═══
        // Anuluje bieżący pomiar (jeśli trwa). Nie generuje eventu.
        setLed(0x00);
        slaveState = IDLE;
        Serial.println("[CMD] OFF → LED wyłączony");
        break;
      }
    }
  }

  // ═══════════════════════════════════════════
  // KROK 2: Obsługa stanu ACTIVE (LED zapalony)
  // ═══════════════════════════════════════════
  if (slaveState == ACTIVE) {

    // --- Sprawdź przycisk (aktywny LOW, debouncing sprzętowy) ---
    if (digitalRead(PIN_SWITCH) == LOW) {
      // ═══════════════════════════════════════
      // HIT: Gracz wcisnął przycisk w czasie!
      // ═══════════════════════════════════════
      //
      // Oblicz czas reakcji lokalnie (rozproszone mierzenie, doc 02):
      // reactionTime = teraz - moment_zapalenia_LED
      // Master NIE mierzy tego czasu — dostaje gotowy wynik od Slave'a
      uint16_t reaction = (uint16_t)(millis() - lightStartMs);

      setLed(0x00);       // Natychmiastowe zgaszenie LED
      slaveState = IDLE;  // Powrót do stanu bezczynności

      Serial.printf("[HIT] Czas reakcji: %d ms\n", reaction);

      // Wyślij odpowiedź do Mastera: EVT_HIT + zmierzony czas
      sendResponse(EVT_HIT, reaction);
    }
    // --- Sprawdź timeout (tylko jeśli onTime > 0) ---
    // Jeśli onTime == 0 → pod czeka w nieskończoność (tryb Tug of War / Sequence)
    else if (currentOnTime > 0 && (millis() - lightStartMs) >= currentOnTime) {
      // ═══════════════════════════════════════
      // MISS: Upłynął czas bez reakcji gracza
      // ═══════════════════════════════════════
      setLed(0x00);
      slaveState = IDLE;

      Serial.printf("[MISS] Timeout po %d ms\n", currentOnTime);

      // Wyślij odpowiedź do Mastera: EVT_MISS + pełny czas timeoutu
      sendResponse(EVT_MISS, currentOnTime);
    }
  }
}
