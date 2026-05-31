# PodTrainer - Aplikacja Mobilna (Vue 3, Capacitor, Pinia)

## 1. Rola Aplikacji
Aplikacja mobilna to "Mózg Konfiguracyjny". Buduje schemat gry z interfejsu UI, wysyła go do Mastera przez Capacitor BLE i biernie nasłuchuje wyników do renderowania licznika czasu, punktów i statystyk.

## 2. Zarządzanie Stanem (Pinia Stores)
W celu zachowania czystej architektury stan jest podzielony:
- **`useBleStore`:** Zarządza cyklem życia Bluetooth. Przechowuje `deviceId`, status połączenia, zarządza procesem skanowania i bezpośrednimi zapisami/odczytami GATT.
- **`useGameStore`:** Przechowuje aktualny wynik (`score`), czas gry do końca, statystyki czasów reakcji graczy oraz przetwarza surowe notyfikacje BLE (`0x21`, `0x22`) przesyłane z `useBleStore`.

## 3. Architektura Widoków (DaisyUI/Tailwind)
1. **Device Setup View (`/settings`):** - Wyszukiwanie urządzeń, łączenie z Masterem.
   - Opcja wybrania puli biorących udział Podów (wysyła komendę `0x10` "Ping", aby wybrane Pody zaczęły migać fizycznie).
2. **Dashboard / Game Select (`/`):**
   - Kafelki wyboru trybów gry z zapisanymi domyślnie schematami.
   - Formularz parametrów (czas trwania, trudność/timeout).
3. **Active Game View (`/play`):**
   - Duży licznik odliczający (obsługiwany przez logikę UI, zsynchronizowany ze startem na Masterze).
   - Reaktywne aktualizacje wyników z Pinia w czasie rzeczywistym po otrzymaniu powiadomienia `Hit`.
   - Przycisk awaryjnego zatrzymania gry (komenda `0x12` do Mastera).
4. **Post-Game Results View (`/results`):**
   - Wyświetla zgromadzone statystyki z `useGameStore` po otrzymaniu flagi `0x20` (Game Over) od Mastera.
   - Oblicza średni, najszybszy i najwolniejszy czas reakcji gracza.