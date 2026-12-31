# PodTrainer - Architektura i Hardware (v3.0 — ESP-NOW)

## 1. Topologia Systemu
System PodTrainer składa się z 2 do 16 urządzeń opartych na układzie ESP32-C3 (bez zewnętrznych modułów radiowych NRF24L01):
- **1x Master (ID: 1):** Zarządza komunikacją **BLE** (NUS) z aplikacją mobilną oraz **ESP-NOW** z urządzeniami Slave (wbudowane współistnienie WiFi + BLE w ESP32-C3). Fizycznie bierze udział w grze jako Pod `ID=1`.
- **1x–15x Slave (ID: 2–16):** Komunikują się z Masterem przez **ESP-NOW** (`WIFI_PS_NONE`, odbiornik stale aktywny). Identyfikatory są ustawiane przez `#define SLAVE_ID`.

## 2. Zasilanie i Przycisk
- Każde urządzenie posiada fizyczny włącznik zasilania (przetwornica S09 SEPIC → `3.3 V` na pin `3V3`).
- Oba firmware'y realizują **programowy debouncing przycisku (30 ms)** oraz detekcję zbocza opadającego (*anti-hold*).

## 3. Mapowanie Pinów (ESP32-C3, PCB v2.0)

> **Gdzie zmienić numery PIN-ów w kodzie:**
> 1. **`arduino/pod_master/pod_master.ino`** — `SEKCJA 1: DEFINICJE PINÓW`
> 2. **`arduino/pod_slave/pod_slave.ino`** — `SEKCJA 1: DEFINICJE PINÓW`

| Komponent | Makro w kodzie | Pin (PCB v2.0) | Opis / Stan aktywny |
| :--- | :--- | :--- | :--- |
| LED R | `PIN_LED_R` | `GPIO6` | Stan wysoki (`HIGH`) |
| LED G | `PIN_LED_G` | `GPIO5` | Stan wysoki (`HIGH`) |
| LED B | `PIN_LED_B` | `GPIO10` | Stan wysoki (`HIGH`) |
| Switch | `PIN_SWITCH` | `GPIO20` | Stan niski (`LOW`), programowy debounce 30 ms |

*Uwaga: Zewnętrzne moduły NRF24L01 nie są już używane (można je wypiąć z gniazda `MK1`). System programowo obsługuje 7 podstawowych kolorów binarnych RGB.*
