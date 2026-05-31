# PodTrainer - Protokół BLE i Silnik Gry

## 1. Założenia Silnika Gry na Masterze
Master działa jako niezależna maszyna stanów (Game Engine). Aplikacja mobilna wysyła do Mastera jedynie jednorazowy, spakowany zbiór reguł gry (Game Schema) przed startem. Cała logika (losowanie podów z użyciem sprzętowego RNG w ESP32, sprawdzanie limitów) odbywa się na Masterze bez udziału aplikacji w czasie rzeczywistym.

## 2. UUID Serwisów i Charakterystyk BLE
- **Service UUID:** `6E400001-B5A3-F393-E0A9-E50E24DCCA9E`
- **RX UUID (App -> Master):** `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` (Write)
- **TX UUID (Master -> App):** `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` (Notify)

## 3. Zunifikowany Schemat Gry (App -> Master, Bajty 0-15)
Struktura danych przesyłana do Mastera w celu zainicjowania gry (Command `0x11` w Bajcie 0):

| Bajt | Parametr | Typ | Opis |
| :--- | :--- | :--- | :--- |
| 0 | `CMD_ID` | `uint8_t` | `0x11` = Start gry, `0x10` = Ping/Identyfikacja, `0x12` = Stop |
| 1 | `MODE` | `uint8_t` | `1`=Random Strike, `2`=Sequence, `3`=Tug of War |
| 2-3 | `PODS` | `uint16_t` | Maska bitowa aktywnych Podów (Bit 0 = ID 1, Bit 15 = ID 16) |
| 4-5 | `TIME_LIM` | `uint16_t` | Całkowity czas gry w sekundach (`0` = bez limitu) |
| 6-7 | `SCORE_LIM`| `uint16_t` | Limit punktów kończący grę (`0` = bez limitu) |
| 8-9 | `TIMEOUT` | `uint16_t` | Czas świecenia pojedynczego Poda w ms (trudność) |
| 10-11| `DEL_MIN` | `uint16_t` | Minimalny odstęp między zapaleniami w ms |
| 12-13| `DEL_MAX` | `uint16_t` | Maksymalny odstęp między zapaleniami w ms |
| 14 | `COLORS` | `uint8_t` | Dozwolone kolory w grze (maska bitowa) |
| 15 | `FLAGS` | `uint8_t` | Modyfikatory (np. Bit 0 = tracisz punkt za MISS) |

## 4. Notyfikacje w Czasie Rzeczywistym (Master -> App)
Aplikacja musi nasłuchiwać na Notyfikacje BLE podczas gry:
- `[0x20, 0x00, 0x00, 0x00]` - **Game Over:** Przekroczono limit czasu lub punktów.
- `[0x21, POD_ID, TIME_H, TIME_L]` - **Hit:** Trafienie, `TIME_H/L` to czas reakcji w ms.
- `[0x22, POD_ID, 0x00, 0x00]` - **Miss:** Czas na reakcję upłynął.