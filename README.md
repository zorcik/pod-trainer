# ⚡ PodTrainer (v2.0)

**Reaktywny system treningowy oparty na podach świetlnych ESP32-C3 + NRF24L01 + aplikacja mobilna Vue 3 / Capacitor.**

---

## 🏗 Architektura

```
┌──────────────────┐     BLE NUS (v2.0)        ┌──────────────────────┐
│   📱 Aplikacja   │◄─────────────────────────►│   🟢 Master (ESP32)  │
│  Vue 3 + TS +    │   Game Schema (16B, LE)   │   ID = 1             │
│  Capacitor 7     │   Notyfikacje (9B, BE)    │   FreeRTOS + BLE     │
└──────────────────┘                           └──────────┬───────────┘
                                                          │
                                                   NRF24L01 (2.4 GHz)
                                                   6B/5B z seqId (dedup)
                                                          │
                                       ┌──────────────────┼──────────────────┐
                                       ▼                  ▼                  ▼
                                 🔴 Slave 2         🔵 Slave 3         🟡 Slave N
```

---

## 🔧 Firmware (Arduino / ESP32-C3)

| Plik | Opis |
|------|------|
| [`arduino/pod_master/pod_master.ino`](arduino/pod_master/pod_master.ino) | Firmware Mastera v2.0 — FreeRTOS, BLE NUS (9B notyfikacje), NRF24 z deduplikacją `seqId`, 5 trybów silnika gry |
| [`arduino/pod_slave/pod_slave.ino`](arduino/pod_slave/pod_slave.ino) | Firmware Slave'a v2.0 — NRF24 z deduplikacją `seqId`, programowy debouncing 30 ms + anti-hold, nieblokujący PING |

> ⚠️ **Przed flashowaniem Slave'a** zmień `#define SLAVE_ID 2` w `arduino/pod_slave/pod_slave.ino` na unikalne ID z zakresu `2–16`.

### 📍 Gdzie zmienić numery PIN-ów w kodzie (przy nowej rewizji PCB)

Wszystkie piny są zdefiniowane makrami `#define PIN_*` w **dwóch plikach** (identyczne mapowanie dla Mastera i Slave'ów):

1. **`arduino/pod_master/pod_master.ino`** → **`SEKCJA 1: DEFINICJE PINÓW` (linie 36–46)**
2. **`arduino/pod_slave/pod_slave.ino`** → **`SEKCJA 1: DEFINICJE PINÓW` (linie 37–47)**

| Makro | Obecny pin (PCB v1.0) | Funkcja | Uwagi do rewizji PCB v1.1 |
|-------|-----------------------|---------|---------------------------|
| `PIN_NRF_MISO` | `GPIO3` | SPI MISO → NRF24 | OK |
| `PIN_NRF_MOSI` | `GPIO4` | SPI MOSI → NRF24 | OK |
| `PIN_NRF_SCK` | `GPIO2` | SPI SCK → NRF24 | Pin strapping — opcjonalnie przenieść na `GPIO1` |
| `PIN_NRF_CSN` | `GPIO8` | NRF24 CSN | Pin strapping + LED płytki — opcjonalnie przenieść na `GPIO0` |
| `PIN_NRF_CE` | `GPIO7` | NRF24 CE | OK |
| `PIN_LED_R` | `GPIO5` | LED Czerwona (HIGH = ON) | OK |
| `PIN_LED_G` | `GPIO9` | LED Zielona (HIGH = ON) | **⚠️ Pin BOOT ESP32-C3 — przenieść np. na `GPIO6`** |
| `PIN_LED_B` | `GPIO10` | LED Niebieska (HIGH = ON) | OK |
| `PIN_SWITCH` | `GPIO20` | Przycisk (aktywny LOW) | Debouncing realizowany programowo (30 ms) |

---

## 🎮 Tryby gry (8 grywalnych scenariuszy)

### Singleplayer
| Tryb | Silnik | Mechanika |
|------|--------|-----------|
| ⚡ **Reflex Strike** | `MODE_RANDOM` | Losowe pody bez powtórzeń pod rząd, gra na czas |
| 🎯 **Go / No-Go** | `MODE_RANDOM + DECOY` | Uderzaj zielone (`+1`), ignoruj czerwone pułapki (`-2`) |
| 🏃 **Baza Sprint** | `MODE_HOME_BASE` | Naprzemiennie: losowy cel ↔ baza (Pod #1) |
| 🔥 **Turbo Przetrwanie** | `MODE_SPEED_RAMP` | Każde trafienie przyspiesza o 5%, 3 życia |
| 🏋️ **Iron Man** | `MODE_RANDOM + PENALTY` | Do limitu punktów, pudło odejmuje 1 pkt |
| 🧠 **Simon Says** | `MODE_SEQUENCE` | Rosnąca sekwencja pamięciowa |

### Multiplayer (2 graczy)
| Tryb | Silnik | Mechanika |
|------|--------|-----------|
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
