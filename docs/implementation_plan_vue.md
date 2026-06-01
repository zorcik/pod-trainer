# PodTrainer — Aplikacja Mobilna (Vue 3 + Pinia + BLE)

Pełna przebudowa frontendu: warstwa danych (BLE, stores), router, 4 widoki UI w DaisyUI dark theme.

## Proposed Changes

### Warstwa danych — BLE Service + Pinia Stores

---

#### [MODIFY] [BLEService.js](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/services/BLEService.js)

Pełny rewrite. Klasa bezstanowa (stan w stores) z metodami:
- `initialize()` — jednorazowa inicjalizacja `BleClient`
- `scan(duration)` — skan z callbackiem, zwraca promise z wynikami
- `connect(deviceId, onDisconnect)` — łączy, zwraca promise
- `disconnect(deviceId)` — rozłącza
- `write(deviceId, data: Uint8Array)` — zapis do RX UUID (`6E400002-...`)
- `startNotifications(deviceId, callback)` — subskrypcja TX UUID (`6E400003-...`)
- `stopNotifications(deviceId)` — anuluje subskrypcję

UUID-y jako stałe na górze pliku (zgodne z `pod_master.ino`).

---

#### [NEW] [useBleStore.js](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/stores/useBleStore.js)

Pinia store zarządzający cyklem życia Bluetooth:

| Stan | Typ | Opis |
|------|-----|------|
| `deviceId` | `string\|null` | ID połączonego Mastera |
| `isConnected` | `boolean` | Status połączenia |
| `isScanning` | `boolean` | Trwa skanowanie |
| `scanResults` | `array` | Znalezione urządzenia |

Akcje: `startScan()`, `connectToDevice(device)`, `disconnect()`, `sendGameSchema(schema)`, `sendPing(podsMask)`, `sendStop()`

---

#### [NEW] [useGameStore.js](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/stores/useGameStore.js)

Pinia store — serce logiki gry:

**Stan reaktywny:**
- `isGameActive`, `gameMode`, `gameStartTime`
- `score` (singleplayer), `playerScores: {1: 0, 2: 0}` (multiplayer)  
- `reactionTimes: []` — tablica wszystkich czasów reakcji (dla statystyk)
- `hits`, `misses` — liczniki trafień/pudeł
- `timeLeft` — odliczanie (timer UI)
- `lastGameSchema` — ostatni payload do "Graj Ponownie"

**Kluczowe metody:**

1. `buildGameSchema(config)` → `Uint8Array(16)` — buduje payload z obiektu konfiguracyjnego:
   ```js
   // Operacja bitowa: tworzenie maski podów
   // np. 6 podów → bity 0-5 → (1 << 6) - 1 = 0x3F
   const podsMask = (1 << podCount) - 1;
   
   // Little-endian zapis uint16: view.setUint16(offset, value, true)
   ```

2. `handleNotification(dataView)` — parser notyfikacji BLE:
   ```js
   const eventId = dataView.getUint8(0);
   // 0x21 HIT: czas reakcji big-endian z bajtów 2-3
   // reactionTime = (byte2 << 8) | byte3
   const reactionTime = (dataView.getUint8(2) << 8) | dataView.getUint8(3);
   ```

3. `startGame(config)` — buduje schema, wysyła przez BLE, startuje timer UI
4. `stopGame()` — wysyła CMD 0x12, czyści stan
5. Computed: `averageReaction`, `bestReaction`, `hitRatio`

---

### Router + Widoki

---

#### [MODIFY] [index.ts](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/router/index.ts)

4 trasy:
- `/` → `DashboardView` (wybór gry)
- `/settings` → `SetupView` (BLE setup)
- `/play` → `ActiveGameView` (trwająca gra)
- `/results` → `ResultsView` (podsumowanie)

---

#### [MODIFY] [App.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/App.vue)

Nowy layout: DaisyUI bottom tab bar (mobilny) zamiast drawer. Dark theme (`data-theme="dark"`). 3 taby: Dashboard, Play (ukryty w tab bar, dostępny programowo), Settings.

---

#### [NEW] [SetupView.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/views/SetupView.vue)

Ekran BLE: skan, lista urządzeń, łączenie, suwak podów, przycisk Ping. Oparty na `useBleStore`.

---

#### [NEW] [DashboardView.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/views/DashboardView.vue)

Grid kart z grami (doc 05/06): Reflex Strike, Iron Man, Simon Says, Color Clash, Tug of War, Whack-a-Mole. Każda karta to preset Game Schema. Kliknięcie → formularz parametrów → start.

---

#### [NEW] [ActiveGameView.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/views/ActiveGameView.vue)

Ekran trwającej gry (doc 06):
- Ogromny timer `MM:SS` (pulsuje < 10s)
- Wynik dynamiczny (single/multi)
- Przycisk STOP

---

#### [NEW] [ResultsView.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/views/ResultsView.vue)

Podsumowanie po Game Over (doc 06):
- Punkty, skuteczność, średni/najszybszy czas
- "Graj Ponownie" / "Wróć do Menu"

---

### Pliki do usunięcia / zastąpienia

#### [DELETE] [HomeView.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/views/HomeView.vue)
#### [DELETE] [AboutView.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/views/AboutView.vue)
#### [DELETE] [ContactUsView.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/views/ContactUsView.vue)
#### [DELETE] [SettingsView.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/views/SettingsView.vue)

Stare widoki PoC — zastąpione nowymi.

---

### Pliki pomocnicze

#### [MODIFY] [main.css](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/assets/main.css)

Oczyszczony CSS: tylko `@import "tailwindcss"` + `@plugin "daisyui"` + minimalne globalne style (font import, safe area padding). Usunięty custom loader CSS.

#### [MODIFY] [navigation.ts](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/config/navigation.ts)

Zaktualizowane wpisy nawigacji do nowych tras.

#### [MODIFY] [index.html](file:///c:/xampp/htdocs/work/training-pod-capacitor/index.html)

Dodany `data-theme="dark"` do `<html>`, poprawiony title, Google Fonts link (Inter).

## Verification Plan

### Manual Verification
- `npm run dev` — sprawdzenie czy app się buduje bez błędów
- Nawigacja między 4 widokami
- Wizualna weryfikacja dark theme, kart gier, layoutu timera
