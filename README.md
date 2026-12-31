# ⚡ PodTrainer (v3.0 — ESP-NOW + BLE)

**Reaktywny system treningowy oparty na podach świetlnych ESP32-C3 (wbudowane radio ESP-NOW + BLE) oraz aplikacji mobilnej Vue 3 / Capacitor.**

---

## 🏗 Architektura

```
┌──────────────────┐     BLE NUS (v2.0)        ┌──────────────────────┐
│   📱 Aplikacja   │◄─────────────────────────►│   🟢 Master (ESP32)  │
│  Vue 3 + TS +    │   Game Schema (16B, LE)   │   ID = 1             │
│  Capacitor 7     │   Notyfikacje (9B, BE)    │   FreeRTOS+BLE+ESPNOW│
└──────────────────┘                           └──────────┬───────────┘
                                                          │
                                                ESP-NOW (2.4 GHz, ch 6)
                                                Broadcast + magic + seqId
                                                          │
                                       ┌──────────────────┼──────────────────┐
                                       ▼                  ▼                  ▼
                                 🔴 Slave 2         🔵 Slave 3         🟡 Slave N
```

---

## 🔧 Firmware (Arduino / ESP32-C3)

> Nie wymaga żadnych zewnętrznych bibliotek (bez `RF24` i bez modułów NRF24L01) — korzysta wyłącznie z wbudowanego pakietu ESP32 Arduino Core (`WiFi`, `esp_now`, `BLEDevice`).

| Plik | Opis |
|------|------|
| [`arduino/pod_master/pod_master.ino`](arduino/pod_master/pod_master.ino) | Firmware Mastera v3.0 — FreeRTOS, BLE NUS (9B notyfikacje), ESP-NOW + współistnienie BLE, 6 trybów silnika gry |
| [`arduino/pod_slave/pod_slave.ino`](arduino/pod_slave/pod_slave.ino) | Firmware Slave'a v3.0 — ESP-NOW (`WIFI_PS_NONE`), deduplikacja `seqId`, programowy debouncing 30 ms + anti-hold |

> ⚠️ **Przed flashowaniem Slave'a** zmień `#define SLAVE_ID 2` w `arduino/pod_slave/pod_slave.ino` na unikalne ID z zakresu `2–16`.

### 📍 Pinout (PCB v2.0 — bez zewnętrznego NRF24) i gdzie zmienić numery PIN-ów

Wszystkie piny są zdefiniowane makrami `#define PIN_*` w **dwóch plikach** (identyczne mapowanie dla Mastera i Slave'ów):

1. **`arduino/pod_master/pod_master.ino`** → **`SEKCJA 1: DEFINICJE PINÓW`**
2. **`arduino/pod_slave/pod_slave.ino`** → **`SEKCJA 1: DEFINICJE PINÓW`**

| Makro | Pin (PCB v2.0) | Funkcja |
|-------|----------------|---------|
| `PIN_LED_R` | `GPIO6` | LED Czerwona (HIGH = ON) |
| `PIN_LED_G` | `GPIO5` | LED Zielona (HIGH = ON) |
| `PIN_LED_B` | `GPIO10` | LED Niebieska (HIGH = ON) |
| `PIN_SWITCH` | `GPIO20` | Przycisk (aktywny LOW, programowy debounce 30 ms) |

---

## 🎮 Tryby gry (9 grywalnych scenariuszy)

### Singleplayer
| Tryb | Silnik | Mechanika |
|------|--------|-----------|
| ⚡ **Reflex Strike** | `MODE_RANDOM` | Losowe pody bez powtórzeń pod rząd, gra na czas |
| 🎯 **Go / No-Go** | `MODE_RANDOM + DECOY` | Uderzaj zielone (`+1`), ignoruj czerwone pułapki (`-2`) |
| 🏃 **Baza Sprint** | `MODE_HOME_BASE` | Naprzemiennie: losowy cel ↔ baza (Pod #1) |
| 🔥 **Turbo Przetrwanie** | `MODE_SPEED_RAMP` | Każde trafienie przyspiesza o 5%, 3 życia |
| 🏋️ **Iron Man** | `MODE_RANDOM + PENALTY` | Do limitu punktów, pudło odejmuje 1 pkt |
| 🧠 **Simon Says** | `MODE_SEQUENCE` | Rosnąca sekwencja pamięciowa |

### Multiplayer (2–6 graczy)
| Tryb | Silnik | Mechanika |
|------|--------|-----------|
| 🌈 **Wyścig Kolorów** | `MODE_COLOR_PARTY` | **2–6 graczy**, każdy ma własny kolor (min. podów = liczba graczy), wygrywa najwięcej trafień |
| ⚔️ **Strefa 1v1** | `MODE_DUEL_ZONES` | Dwie rozłączne strefy (po połowie podów), niezależne tempo P1 vs P2 |
| 💥 **Gorączka Duo** | `MODE_RANDOM + MULTI_LIGHT` | Wiele podów jednocześnie w kolorach obu graczy |

---

## 📱 Aplikacja mobilna (Vue 3 + TypeScript + Pinia + Capacitor 7)

```
src/
├── services/BLEService.ts      # Wrapper @capacitor-community/bluetooth-le
├── stores/
│   ├── useBleStore.ts          # Połączenie BLE, błędy, zapisana liczba podów
│   └── useGameStore.ts         # 8 presetów, builder 16B, parser 9B, WakeLock, Haptics
├── views/
│   ├── DashboardView.vue       # Filtry 1P/2P, karty gier, modal konfiguracji
│   ├── SetupView.vue           # Skan BLE, łączenie, konfiguracja liczby podów, Ping
│   ├── ActiveGameView.vue      # Zegar, życia, wyniki 1P/2P na żywo z Mastera, STOP
│   └── ResultsView.vue         # Podsumowanie 1P/2P, zwycięzca, wykres reakcji
├── router/index.ts
├── App.vue                     # Nawigacja + obsługa przycisku Back na Androidzie
└── main.ts
```

### Uruchomienie

```bash
npm install
npm run dev
npm run build
npx cap sync android
npx cap open android
```

---

## 📚 Dokumentacja techniczna

- [`docs/01_Architecture_Hardware.md`](docs/01_Architecture_Hardware.md) — architektura, pinout i instrukcja zmiany pinów
- [`docs/02_NRF24_Protocol_RTOS.md`](docs/02_NRF24_Protocol_RTOS.md) — protokół NRF24 v2.0 (deduplikacja `seqId`) i FreeRTOS
- [`docs/03_BLE_Game_Engine.md`](docs/03_BLE_Game_Engine.md) — protokół BLE NUS v2.0 (16B schema / 9B notyfikacje)
- [`docs/04_App_UI_State.md`](docs/04_App_UI_State.md) — architektura stanu aplikacji
- [`docs/05_Game_Scenarios.md`](docs/05_Game_Scenarios.md) — pełny opis 8 grywalnych scenariuszy
- [`docs/06_UI_UX_Design.md`](docs/06_UI_UX_Design.md) — wytyczne UI/UX
