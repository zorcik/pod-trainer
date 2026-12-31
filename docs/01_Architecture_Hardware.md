# PodTrainer - Architektura i Hardware (PCB v2.0)

## 1. Topologia Systemu
System PodTrainer składa się z 2 do 16 urządzeń opartych na układzie ESP32-C3 + oryginalnym module NRF24L01+:
- **1x Master (ID: 1):** Zarządza komunikacją BLE (NUS) z aplikacją mobilną oraz radiową NRF24L01+ z urządzeniami Slave. Fizycznie bierze udział w grze jako Pod `ID=1`.
- **1x–15x Slave (ID: 2–16):** Komunikują się wyłącznie z Masterem przez NRF24L01+ (`AutoAck`, 250 kbps, `PA_MAX`). Identyfikatory są ustawiane przez `#define SLAVE_ID`.

## 2. Zasilanie i Przycisk
- Przetwornica S09 SEPIC zasila szynę `3V3` (pin 14 ESP32-C3, NRF24 oraz anody LED).
- Oba firmware'y realizują **programowy debouncing przycisku (30 ms)** oraz detekcję zbocza opadającego (*anti-hold*).

## 3. Mapowanie Pinów (ESP32-C3, PCB v2.0)

> **Gdzie zmienić numery PIN-ów w kodzie:**
> 1. **`arduino/pod_master/pod_master.ino`** — `SEKCJA 1: DEFINICJE PINÓW`
> 2. **`arduino/pod_slave/pod_slave.ino`** — `SEKCJA 1: DEFINICJE PINÓW`

| Komponent | Makro w kodzie | Pin (PCB v2.0) | Opis / Stan aktywny |
| :--- | :--- | :--- | :--- |
| NRF24 MISO | `PIN_NRF_MISO` | `GPIO3` | SPI MISO |
| NRF24 MOSI | `PIN_NRF_MOSI` | `GPIO4` | SPI MOSI |
| NRF24 SCK | `PIN_NRF_SCK` | `GPIO1` | SPI Clock |
| NRF24 CSN | `PIN_NRF_CSN` | `GPIO0` | SPI Chip Select |
| NRF24 CE | `PIN_NRF_CE` | `GPIO7` | SPI Chip Enable |
| LED R | `PIN_LED_R` | `GPIO6` | Stan wysoki (`HIGH`) |
| LED G | `PIN_LED_G` | `GPIO5` | Stan wysoki (`HIGH`) |
| LED B | `PIN_LED_B` | `GPIO10` | Stan wysoki (`HIGH`) |
| Switch | `PIN_SWITCH` | `GPIO20` | Stan niski (`LOW`), programowy debounce 30 ms |
