# ⚡ PodTrainer

**Reaktywny system treningowy oparty na podach świetlnych.**

Wielomodułowy projekt łączący firmware embedded (ESP32-C3) z aplikacją mobilną (Vue 3 + Capacitor), zaprojektowany do treningu szybkości reakcji, koordynacji i pamięci.

---

## 📖 Spis treści

- [Opis systemu](#-opis-systemu)
- [Architektura](#-architektura)
- [Firmware (Arduino)](#-firmware-arduino)
- [Aplikacja mobilna](#-aplikacja-mobilna)
- [Tryby gry](#-tryby-gry)
- [Dokumentacja techniczna](#-dokumentacja-techniczna)
- [Uruchomienie](#-uruchomienie)
- [Stack technologiczny](#-stack-technologiczny)

---

## 🎯 Opis systemu

PodTrainer to system składający się z fizycznych podów świetlnych (LED RGB + przycisk) oraz aplikacji mobilnej sterującej rozgrywką. Pody zapalają się losowo, w sekwencjach lub naprzemiennie — zadaniem gracza jest reagowanie na światło jak najszybciej.

**Kluczowe cechy:**
- 🏃 **Trening reakcji** — precyzyjny pomiar czasu w milisekundach
- 🧠 **Trening pamięci** — tryb Simon Says z rosnącą sekwencją
- 👥 **Multiplayer** — tryby 1v1 z kolorami przypisanymi do graczy
- 📱 **Sterowanie BLE** — konfiguracja i monitoring z telefonu
- 📊 **Statystyki** — skuteczność, średni/najszybszy czas reakcji

---

## 🏗 Architektura

```
┌──────────────────┐         BLE (NUS)         ┌──────────────────────┐
│   📱 Aplikacja   │◄─────────────────────────►│   🟢 Master (ESP32)  │
│   Vue 3 + Cap.   │   Game Schema (16B)       │   ID = 1             │
│                  │   Notyfikacje (4B)         │   FreeRTOS + BLE     │
└──────────────────┘                            └──────────┬───────────┘
                                                           │
                                                    NRF24L01 (2.4 GHz)
                                                           │
                                        ┌──────────────────┼──────────────────┐
                                        │                  │                  │
                                  ┌─────▼─────┐    ┌──────▼──────┐   ┌──────▼──────┐
                                  │ 🔴 Slave 2 │    │ 🔵 Slave 3  │   │ 🟡 Slave N  │
                                  │  ESP32-C3  │    │  ESP32-C3   │   │  ESP32-C3   │
                                  │  NRF24 only│    │  NRF24 only │   │  NRF24 only │
                                  └────────────┘    └─────────────┘   └─────────────┘
```

| Warstwa | Technologia | Komunikacja |
|---------|------------|-------------|
| Aplikacja mobilna | Vue 3, Pinia, Capacitor | BLE (Nordic UART Service) |
| Master (Pod ID=1) | ESP32-C3, Arduino Core, FreeRTOS | BLE ↔ App, NRF24 ↔ Slave'y |
| Slave (Pod ID 2-16) | ESP32-C3, Arduino Core | NRF24 ↔ Master |

---

## 🔧 Firmware (Arduino)

Firmware dla mikrokontrolerów ESP32-C3 w środowisku Arduino Core.

### Pliki

| Plik | Opis | Rozmiar |
|------|------|---------|
| [`arduino/pod_master.ino`](arduino/pod_master.ino) | Firmware Mastera — FreeRTOS, BLE NUS, NRF24, Game Engine (3 tryby) | ~620 linii |
| [`arduino/pod_slave.ino`](arduino/pod_slave.ino) | Firmware Slave'a — prosta pętla, NRF24, rozproszony pomiar reakcji | ~260 linii |

### Master (`pod_master.ino`)

Urządzenie nadrzędne, które:
- Odbiera konfigurację gry z aplikacji mobilnej przez **BLE** (Nordic UART Service)
- Zarządza komunikacją **NRF24L01** z podami Slave (ID 2-16)
- Uruchamia **silnik gry** z 3 trybami (Random Strike, Sequence, Tug of War)
- **Uczestniczy w grze** jako Pod ID=1 (wirtualizacja przez kolejkę FreeRTOS)

**Architektura FreeRTOS:**

| Zadanie | Priorytet | Rola |
|---------|-----------|------|
| `taskNrf` | 2 | Radio NRF24 TX/RX (half-duplex) |
| `taskLocalPod` | 2 | Wirtualizacja Mastera jako Pod ID=1 |
| `taskGameEngine` | 1 | Maszyna stanów gry |

| Kolejka | Kierunek | Opis |
|---------|----------|------|
| `xQueueBleRx` | BLE → Engine | Schematy gry z aplikacji |
| `xQueueNrfTx` | Engine → NRF | Pakiety do Slave'ów |
| `xQueueGameEvents` | NRF/Local → Engine | Zdarzenia HIT/MISS |
| `xQueueLocalCmd` | Engine → Local | Komendy do poda Mastera |

### Slave (`pod_slave.ino`)

Prosty pod reagujący na komendy Mastera:
- WiFi i BLE **wyłączone** (oszczędność energii)
- **Rozproszony pomiar** czasu reakcji (timer lokalny na Slave, Master dostaje gotowy wynik)
- Prosta maszyna stanów: `IDLE ↔ ACTIVE`

> ⚠️ **Przed flashowaniem** zmień `#define SLAVE_ID 2` na unikalne ID (2-16) dla każdego urządzenia.

### Pinout (wspólny dla Master i Slave)

| Pin | Funkcja |
|-----|---------|
| GPIO2 | SPI SCK → NRF24 |
| GPIO3 | SPI MISO → NRF24 |
| GPIO4 | SPI MOSI → NRF24 |
| GPIO7 | NRF24 CE |
| GPIO8 | NRF24 CSN |
| GPIO5 | LED Czerwona |
| GPIO9 | LED Zielona |
| GPIO10 | LED Niebieska |
| GPIO20 | Przycisk (LOW = wciśnięty, debouncing sprzętowy) |

---

## 📱 Aplikacja mobilna

Aplikacja sterująca w Vue 3 (Composition API) + Pinia + Capacitor, komunikująca się z Masterem przez Bluetooth Low Energy.

### Struktura źródłowa

```
src/
├── services/
│   └── BLEService.js          # Bezstanowy wrapper @capacitor-community/bluetooth-le
├── stores/
│   ├── useBleStore.js          # Pinia: scan, connect, komendy BLE
│   └── useGameStore.js         # Pinia: Game Schema, parser notyfikacji, timer, presety
├── views/
│   ├── DashboardView.vue       # Karty gier + modal konfiguracji
│   ├── SetupView.vue           # Skan BLE, łączenie, test podów (Ping)
│   ├── ActiveGameView.vue      # Pełnoekranowy timer + wynik na żywo
│   └── ResultsView.vue         # Podsumowanie: statystyki + mini wykres
├── router/index.ts             # 4 trasy
├── App.vue                     # Layout: top header + bottom tabs
├── assets/main.css             # Tailwind v4 + DaisyUI dark theme
└── main.ts                     # Entry point
```

### Kluczowe elementy

**Game Schema Builder** — buduje 16-bajtowy payload gry z operacjami bitowymi:
```javascript
// Maska podów: (1 << podCount) - 1
// np. 6 podów → (1 << 6) - 1 = 0x3F (bity 0-5)
const podsMask = (1 << config.podCount) - 1;
view.setUint16(2, podsMask, true); // Little-endian
```

**Notification Parser** — składa czas reakcji z 2 bajtów big-endian:
```javascript
// HIT (0x21): [EVENT_ID, POD_ID, TIME_H, TIME_L]
const reactionTime = (dataView.getUint8(2) << 8) | dataView.getUint8(3);
// np. 0x01, 0xF4 → (1 << 8) | 244 = 500 ms
```

---

## 🎮 Tryby gry

### Singleplayer

| Tryb | Opis | Mechanika |
|------|------|-----------|
| ⚡ **Reflex Strike** | Trening szybkości | Pody zapalają się losowo, zgaś jak najszybciej |
| 🏋️ **Iron Man** | Maraton na przetrwanie | Zdobądź limit punktów; pudło = -1 pkt |
| 🧠 **Simon Says** | Pamięć absolutna | Zapamiętaj i odtwórz rosnącą sekwencję |

### Multiplayer (2 graczy)

| Tryb | Opis | Mechanika |
|------|------|-----------|
| 🥊 **Color Clash** | Pojedynek 1v1 | Poluj na pody w swoim kolorze |
| 🤝 **Tug of War** | Przeciąganie liny | Kto pierwszy uderzy, przesuwa kursor |
| 🔥 **Gorączka** | Whack-a-Mole Duo | Wiele podów naraz, czyść swój kolor |

---

## 📚 Dokumentacja techniczna

Pełna specyfikacja projektu znajduje się w katalogu [`docs/`](docs/):

| Plik | Temat |
|------|-------|
| [`01_Architecture_Hardware.md`](docs/01_Architecture_Hardware.md) | Architektura systemu, topologia sieci, pinout ESP32-C3 |
| [`02_NRF24_Protocol_RTOS.md`](docs/02_NRF24_Protocol_RTOS.md) | Protokół NRF24L01, struktury pakietów, strategia FreeRTOS |
| [`03_BLE_Game_Engine.md`](docs/03_BLE_Game_Engine.md) | BLE Nordic UART Service, Game Schema (16B), format notyfikacji |
| [`04_App_UI_State.md`](docs/04_App_UI_State.md) | Architektura aplikacji, Pinia stores, przepływ danych |
| [`05_Game_Scenarios.md`](docs/05_Game_Scenarios.md) | Scenariusze gier, payloady binarne, flagi modyfikatorów |
| [`06_UI_UX_Design.md`](docs/06_UI_UX_Design.md) | Specyfikacja UI/UX, klasy Tailwind/DaisyUI, layouty ekranów |

---

## 🚀 Uruchomienie

### Wymagania

- **Node.js** ≥ 18
- **Arduino IDE** lub **PlatformIO** z wsparciem ESP32-C3
- **Android Studio** (do budowania APK przez Capacitor)
- Fizyczne moduły: ESP32-C3 + NRF24L01 + LED RGB + przycisk

### Aplikacja mobilna

```bash
# Instalacja zależności
npm install

# Uruchomienie serwera deweloperskiego
npm run dev

# Build produkcyjny
npm run build

# Synchronizacja z Capacitor (Android)
npx cap sync android

# Otwarcie w Android Studio
npx cap open android
```

### Firmware Arduino

1. Otwórz `arduino/pod_master.ino` w Arduino IDE
2. Wybierz płytkę: **ESP32-C3 Dev Module**
3. Zainstaluj biblioteki: `RF24`, `nRF24L01`
4. Wgraj firmware na urządzenie Master

5. Otwórz `arduino/pod_slave.ino`
6. **Zmień `#define SLAVE_ID`** na unikalne ID (2-16)
7. Wgraj firmware na każdy Slave osobno

---

## 🛠 Stack technologiczny

| Warstwa | Technologie |
|---------|------------|
| **Frontend** | Vue 3 (Composition API), Pinia, Vue Router |
| **Stylizacja** | Tailwind CSS v4, DaisyUI v5 (dark theme) |
| **Mobile** | Capacitor 7, @capacitor-community/bluetooth-le |
| **Firmware** | Arduino Core, ESP32-C3, FreeRTOS |
| **Komunikacja** | BLE 4.2 (Nordic UART Service), NRF24L01+ (2.4 GHz) |
| **Ikony** | Heroicons v2 |
| **Typografia** | Inter (Google Fonts) |

---

<p align="center">
  <sub>PodTrainer &copy; 2026 — Zbudowany z ⚡ na ESP32-C3</sub>
</p>
