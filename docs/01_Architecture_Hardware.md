# PodTrainer - Architektura i Hardware

## 1. Topologia Systemu
System PodTrainer składa się z 4 do 16 urządzeń opartych na układzie ESP32-C3.
- **1x Master (ID: 1):** Urządzenie nadrzędne. Zarządza komunikacją BLE z aplikacją mobilną (telefonem) oraz komunikacją radiową (NRF24L01) z urządzeniami Slave. Fizycznie bierze udział w grze (posiada LED i przycisk).
- **3x-15x Slave (ID: 2-16):** Urządzenia podrzędne. Wyłączone moduły WiFi/BLE (oszczędność energii). Komunikują się wyłącznie z Masterem przez NRF24L01. Identyfikatory (ID) są sztywno wgrane w kod (`hardcoded`), nie ma procesu dynamicznego parowania NRF.

## 2. Zasilanie i Zarządzanie Energią
- Każde urządzenie posiada fizyczny włącznik zasilania.
- Brak implementacji trybów Deep Sleep w oprogramowaniu (urządzenia wyłączane sprzętowo).
- Obsługa drgań styków przycisku (Debouncing) zrealizowana całkowicie sprzętowo (Hardware). Oprogramowanie zakłada czysty sygnał.

## 3. Mapowanie Pinów (Pinout ESP32-C3)
Konfiguracja sprzętowa jest zablokowana i obowiązuje wszystkie urządzenia (Master i Slave):

| Komponent | Pin ESP32-C3 | Opis / Stan aktywny |
| :--- | :--- | :--- |
| NRF24 MISO | GPIO3 | SPI MISO |
| NRF24 MOSI | GPIO4 | SPI MOSI |
| NRF24 SCK | GPIO2 | SPI Clock |
| NRF24 CSN | GPIO8 | SPI Chip Select |
| NRF24 CE | GPIO7 | SPI Chip Enable |
| LED R | GPIO5 | Stan Wysoki (HIGH) |
| LED G | GPIO9 | Stan Wysoki (HIGH) |
| LED B | GPIO10 | Stan Wysoki (HIGH) |
| Switch | GPIO20 | Stan Niski (LOW) przez czas wciśnięcia |

*Uwaga: System obsługuje 7 podstawowych kolorów uzyskanych poprzez binarne łączenie stanów HIGH/LOW na pinach RGB (bez PWM).*