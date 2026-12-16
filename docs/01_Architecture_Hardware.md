# PodTrainer - Architektura i Hardware

## 1. Topologia Systemu
System PodTrainer składa się z 2 do 16 urządzeń opartych na układzie ESP32-C3:
- **1x Master (ID: 1):** Urządzenie nadrzędne. Zarządza komunikacją BLE (NUS) z aplikacją mobilną oraz radiową NRF24L01 z urządzeniami Slave. Fizycznie bierze udział w grze (posiada LED i przycisk, wirtualizowane przez kolejkę FreeRTOS).
- **1x–15x Slave (ID: 2–16):** Urządzenia podrzędne bez inicjalizacji WiFi/BLE. Komunikują się wyłącznie z Masterem przez NRF24L01. Identyfikatory są ustawiane przez `#define SLAVE_ID`.

## 2. Zasilanie i Przycisk
- Każde urządzenie posiada fizyczny włącznik zasilania (brak Deep Sleep).
- Od wersji **v2.0** oba firmware'y (`pod_master.ino` i `pod_slave.ino`) realizują **programowy debouncing przycisku (30 ms)** oraz detekcję zbocza opadającego (*anti-hold*), więc działają stabilnie niezależnie od braku filtra RC na PCB v1.0.

## 3. Mapowanie Pinów (ESP32-C3, PCB v1.1) i gdzie je zmienić w kodzie

Konfiguracja pinów jest **identyczna dla Mastera i wszystkich Slave'ów** (wszystkie piny strapping ESP32-C3: `GPIO2`, `GPIO8`, `GPIO9` pozostają wolne).

> **Gdzie zmienić numery PIN-ów w kodzie przy kolejnej rewizji PCB:**
> Zmianę należy wprowadzić **w dwóch miejscach** (`SEKCJA 1: DEFINICJE PINÓW`):
> 1. **`arduino/pod_master/pod_master.ino`** — **linie 32–42** (`#define PIN_NRF_*`, `PIN_LED_*`, `PIN_SWITCH`)
> 2. **`arduino/pod_slave/pod_slave.ino`** — **linie 33–43** (`#define PIN_NRF_*`, `PIN_LED_*`, `PIN_SWITCH`)
>
> Poza tymi dwoma blokami numery GPIO nie występują nigdzie indziej w projekcie (SPI, RF24, LED i przycisk korzystają wyłącznie z makr `PIN_*`).

| Komponent | Makro w kodzie | Pin (PCB v2.0) | Opis / Stan aktywny |
| :--- | :--- | :--- | :--- |
| NRF24 MISO | `PIN_NRF_MISO` | `GPIO3` | SPI MISO |
| NRF24 MOSI | `PIN_NRF_MOSI` | `GPIO4` | SPI MOSI |
| NRF24 SCK | `PIN_NRF_SCK` | `GPIO1` | SPI Clock *(przeniesiony z GPIO2)* |
| NRF24 CSN | `PIN_NRF_CSN` | `GPIO0` | SPI Chip Select *(przeniesiony z GPIO8)* |
| NRF24 CE | `PIN_NRF_CE` | `GPIO7` | SPI Chip Enable |
| LED R | `PIN_LED_R` | `GPIO5` | Stan wysoki (`HIGH`) |
| LED G | `PIN_LED_G` | `GPIO6` | Stan wysoki (`HIGH`) *(przeniesiony z GPIO9)* |
| LED B | `PIN_LED_B` | `GPIO10` | Stan wysoki (`HIGH`) |
| Switch | `PIN_SWITCH` | `GPIO20` | Stan niski (`LOW`), programowy debounce 30 ms |

*Uwaga: System obsługuje 7 podstawowych kolorów binarnych RGB (bez PWM).*
