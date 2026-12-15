# PodTrainer - Architektura i Hardware

## 1. Topologia Systemu
System PodTrainer składa się z 2 do 16 urządzeń opartych na układzie ESP32-C3:
- **1x Master (ID: 1):** Urządzenie nadrzędne. Zarządza komunikacją BLE (NUS) z aplikacją mobilną oraz radiową NRF24L01 z urządzeniami Slave. Fizycznie bierze udział w grze (posiada LED i przycisk, wirtualizowane przez kolejkę FreeRTOS).
- **1x–15x Slave (ID: 2–16):** Urządzenia podrzędne bez inicjalizacji WiFi/BLE. Komunikują się wyłącznie z Masterem przez NRF24L01. Identyfikatory są ustawiane przez `#define SLAVE_ID`.

## 2. Zasilanie i Przycisk
- Każde urządzenie posiada fizyczny włącznik zasilania (brak Deep Sleep).
- Od wersji **v2.0** oba firmware'y (`pod_master.ino` i `pod_slave.ino`) realizują **programowy debouncing przycisku (30 ms)** oraz detekcję zbocza opadającego (*anti-hold*), więc działają stabilnie niezależnie od braku filtra RC na PCB v1.0.

## 3. Mapowanie Pinów (ESP32-C3) i gdzie je zmienić w kodzie

Konfiguracja pinów jest **identyczna dla Mastera i wszystkich Slave'ów**.

> **Gdzie zmienić numery PIN-ów w kodzie przy nowej rewizji PCB:**
> Zmianę należy wprowadzić **w dwóch miejscach** (sekcja `SEKCJA 1: DEFINICJE PINÓW`):
> 1. **`arduino/pod_master/pod_master.ino`** — **linie 36–46** (`#define PIN_NRF_*`, `PIN_LED_*`, `PIN_SWITCH`)
> 2. **`arduino/pod_slave/pod_slave.ino`** — **linie 37–47** (`#define PIN_NRF_*`, `PIN_LED_*`, `PIN_SWITCH`)
>
> Poza tymi dwoma blokami numery GPIO nie występują nigdzie indziej w projekcie (SPI, RF24, LED i przycisk korzystają wyłącznie z makr `PIN_*`).

| Komponent | Makro w kodzie | Obecny pin (PCB v1.0) | Zalecana zmiana w PCB v1.1 |
| :--- | :--- | :--- | :--- |
| NRF24 MISO | `PIN_NRF_MISO` | `GPIO3` | bez zmian |
| NRF24 MOSI | `PIN_NRF_MOSI` | `GPIO4` | bez zmian |
| NRF24 SCK | `PIN_NRF_SCK` | `GPIO2` | opcjonalnie przenieść na `GPIO1` (GPIO2 to strapping pin) |
| NRF24 CSN | `PIN_NRF_CSN` | `GPIO8` | opcjonalnie przenieść na `GPIO0` (GPIO8 to strapping + LED płytki) |
| NRF24 CE | `PIN_NRF_CE` | `GPIO7` | bez zmian |
| LED R | `PIN_LED_R` | `GPIO5` | bez zmian |
| LED G | `PIN_LED_G` | `GPIO9` | **wymagane przeniesienie np. na `GPIO6`** (GPIO9 to pin BOOT ESP32-C3!) |
| LED B | `PIN_LED_B` | `GPIO10` | bez zmian |
| Switch | `PIN_SWITCH` | `GPIO20` | bez zmian (lub `GPIO21`) |

*Uwaga dot. LED w PCB v1.0: System programowo obsługuje 7 podstawowych kolorów binarnych RGB (bez PWM). Aby poprawnie świeciły kolory mieszane (żółty, magenta, biały), w kolejnej rewizji PCB należy zastąpić wspólny rezystor `R4` osobnymi rezystorami na każdej katodzie LED.*
