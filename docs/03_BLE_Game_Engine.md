# PodTrainer - Protokół BLE (v2.0) i Silnik Gry

## 1. Założenia Silnika Gry na Masterze
Master realizuje całą logikę gry (5 trybów) w niezależnym zadaniu `taskGameEngine` i jest jedynym źródłem prawdy dla punktacji (`score1`, `score2`). W przypadku utraty połączenia BLE w trakcie rozgrywki Master automatycznie przerywa grę i gasi wszystkie pody.

## 2. UUID Serwisów i Charakterystyk BLE (Nordic UART Service)
- **Service UUID:** `6E400001-B5A3-F393-E0A9-E50E24DCCA9E`
- **RX UUID (App → Master, Write):** `6E400002-B5A3-F393-E0A9-E50E24DCCA9E`
- **TX UUID (Master → App, Notify):** `6E400003-B5A3-F393-E0A9-E50E24DCCA9E`

## 3. Zunifikowany Schemat Gry (`GameSchema`, App → Master, 16 bajtów, Little-Endian)
| Bajt | Parametr | Typ | Opis |
| :--- | :--- | :--- | :--- |
| 0 | `CMD_ID` | `uint8_t` | `0x10` = Ping, `0x11` = Start gry, `0x12` = Stop, `0x13` = Test koloru LED (`MODE`=pod `0–16`, `COLORS`=`0–7`, `TIMEOUT`=ms) |
| 1 | `MODE` | `uint8_t` | `1`=Random/Decoy, `2`=Sequence, `3`=HomeBase, `4`=DuelZones, `5`=SpeedRamp, `6`=ColorParty (2–6P) |
| 2–3 | `PODS` | `uint16_t` | Maska bitowa aktywnych podów (Bit 0 = ID 1 .. Bit 15 = ID 16) |
| 4–5 | `TIME_LIM` | `uint16_t` | Limit czasu gry w sekundach (`0` = bez limitu) |
| 6–7 | `SCORE_LIM` | `uint16_t` | Limit punktów (`0` = brak) lub liczba żyć w trybie `5` (SpeedRamp) |
| 8–9 | `TIMEOUT` | `uint16_t` | Czas świecenia poda w ms |
| 10–11 | `DEL_MIN` | `uint16_t` | Minimalny odstęp między zapaleniami w ms |
| 12–13 | `DEL_MAX` | `uint16_t` | Maksymalny odstęp między zapaleniami w ms |
| 14 | `COLORS` | `uint8_t` | Tryby 1–5: dolny nibble=Kolor1/P1, górny=Kolor2/P2/Pułapka/Baza; Tryb 6 (`ColorParty`): liczba graczy (`2–6`) |
| 15 | `FLAGS` | `uint8_t` | `0x01`=MISS_PENALTY, `0x04`=MULTI_LIGHT, `0x08`=NO_REPEAT, `0x10`=DECOY, `0x20`=MULTIPLAYER |

## 4. Notyfikacje w Czasie Rzeczywistym (Master → App, 9 bajtów, Big-Endian)
| Bajt | Pole | Typ | Opis |
| :--- | :--- | :--- | :--- |
| 0 | `EVENT_ID` | `uint8_t` | `0x20`=GAME_OVER, `0x21`=HIT, `0x22`=MISS, `0x23`=ROUND_OK, `0x24`=FOUL (pułapka) |
| 1 | `POD_ID` | `uint8_t` | ID poda (`1–16`) lub `0` przy `GAME_OVER`/`ROUND_OK` |
| 2–3 | `VALUE` | `uint16_t` | Czas reakcji w ms (`HIT`/`FOUL`), numer rundy (`ROUND_OK`) lub `0` |
| 4 | `PLAYER_ID` | `uint8_t` | `0`=singleplayer, `1–6`=ID gracza (przy `GAME_OVER`: zwycięzca `0`=remis / `1–6`) |
| 5–6 | `SCORE_1` | `int16_t` | Autorytatywny wynik Gracza 1 / singleplayer (w trybie 6: wynik gracza `PLAYER_ID`) |
| 7–8 | `SCORE_2` | `int16_t` | Autorytatywny wynik Gracza 2 (1v1), pozostałe życia (`SpeedRamp`) lub suma trafień (`ColorParty`) |
