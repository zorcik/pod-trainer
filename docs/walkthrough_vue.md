# PodTrainer Frontend — Walkthrough

## Podsumowanie

Pełna przebudowa frontendu aplikacji mobilnej PodTrainer (Vue 3 + Pinia + Capacitor BLE).
Build: `vite build` ✓ (2.11s, 0 błędów, 371 modułów).

---

## Architektura plików

```
src/
├── services/
│   └── BLEService.js        ← Bezstanowy wrapper BLE (rewrite)
├── stores/
│   ├── useBleStore.js        ← [NOWY] Stan BLE (scan, connect)
│   └── useGameStore.js       ← [NOWY] Logika gry (schema, parser, timer)
├── views/
│   ├── DashboardView.vue     ← [NOWY] Karty gier + modal konfiguracji
│   ├── SetupView.vue         ← [NOWY] BLE setup + test podów
│   ├── ActiveGameView.vue    ← [NOWY] Ekran aktywnej gry
│   └── ResultsView.vue       ← [NOWY] Podsumowanie wyników
├── router/index.ts           ← 4 trasy (dashboard, settings, play, results)
├── App.vue                   ← Nowy layout: top header + bottom tabs
├── config/navigation.ts      ← Zaktualizowane wpisy
├── assets/main.css           ← Tailwind v4 + DaisyUI + custom animations
└── main.ts                   ← Bez zmian
```

**Usunięte pliki PoC:** HomeView, AboutView, ContactUsView, SettingsView, DrawerComponent, MenuButton, BackButton, Loader, useDrawer (11 plików).

---

## Warstwa danych

### [BLEService.js](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/services/BLEService.js)

| Metoda | Opis |
|--------|------|
| `initialize()` | Jednorazowa inicjalizacja BleClient |
| `scan(duration)` | Skan BLE filtrowany po UUID serwisu NUS |
| `connect(deviceId, onDisconnect)` | Połączenie z Masterem |
| `disconnect(deviceId)` | Rozłączenie |
| `write(deviceId, Uint8Array)` | Zapis do RX (App → Master) |
| `startNotifications(deviceId, cb)` | Subskrypcja TX (Master → App) |
| `stopNotifications(deviceId)` | Anulowanie subskrypcji |

UUID-y zgodne z `pod_master.ino`: `6E400001/02/03-B5A3-F393-E0A9-E50E24DCCA9E`

---

### [useBleStore.js](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/stores/useBleStore.js)

Stan reaktywny: `deviceId`, `deviceName`, `isConnected`, `isScanning`, `scanResults`.
Akcje: `startScan()`, `connectToDevice()`, `disconnect()`, `sendGameSchema()`, `sendPing()`, `sendStop()`.

---

### [useGameStore.js](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/stores/useGameStore.js)

**Kluczowe metody z operacjami bitowymi:**

1. **`buildGameSchema(config)` → `Uint8Array(16)`**
   ```js
   // Maska podów: (1 << podCount) - 1
   // 6 podów → (1 << 6) - 1 = 0x3F (bity 0-5)
   const podsMask = (1 << config.podCount) - 1;
   view.setUint16(2, podsMask, true); // Little-endian
   ```

2. **`handleNotification(DataView)` — parser BLE**
   ```js
   // Czas reakcji z HIT (0x21) — big-endian:
   const timeH = dataView.getUint8(2);
   const timeL = dataView.getUint8(3);
   const reactionTime = (timeH << 8) | timeL;
   // np. 0x01, 0xF4 → (1 << 8) | 244 = 500 ms
   ```

**6 presetów gier** (z doc 05): Reflex Strike, Iron Man, Simon Says, Color Clash, Tug of War, Gorączka.

---

## Widoki UI

### [DashboardView.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/views/DashboardView.vue)
Grid `grid-cols-1 md:grid-cols-2` z kartami gier. Kliknięcie → modal DaisyUI z suwakami (czas, trudność, podCount) → START. Waliduje połączenie BLE.

### [SetupView.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/views/SetupView.vue)
Skan BLE → lista urządzeń z siłą sygnału (dBm color-coded) → Połącz. Po połączeniu: suwak podów + przycisk Ping.

### [ActiveGameView.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/views/ActiveGameView.vue)
Pełnoekranowy timer `text-7xl font-black tabular-nums` (pulsuje < 10s). Score (single/multi). STOP button. Watcher na `isGameActive` → auto-redirect do `/results`.

### [ResultsView.vue](file:///c:/xampp/htdocs/work/training-pod-capacitor/src/views/ResultsView.vue)
Statystyki DaisyUI stats: punkty, skuteczność (progress bar), średni/best/worst czas reakcji. Mini bar chart ostatnich 20 reakcji. "Graj Ponownie" / "Wróć do Menu".

---

## Weryfikacja

```
npx vite build
✓ 371 modules transformed
✓ built in 2.11s (0 errors)
```

| Bundle | Rozmiar | Gzip |
|--------|---------|------|
| index.css | 100.60 kB | 18.45 kB |
| index.js | 118.68 kB | 45.26 kB |
| DashboardView.js | 5.33 kB | 2.28 kB |
| SetupView.js | 5.02 kB | 2.15 kB |
| ResultsView.js | 3.77 kB | 1.57 kB |
| ActiveGameView.js | 2.94 kB | 1.23 kB |
