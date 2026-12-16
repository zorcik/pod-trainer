# PodTrainer - Scenariusze Gier (v2.0)

Wszystkie gry są w 100% grywalne na fizycznych 1-przyciskowych podach RGB.
Z katalogu usunięto niegrywalne sprzętowo tryby z v1.0 (*Color Clash z karą Foul* oraz *Tug of War* na wspólnym środkowym podzie), zastępując je nowymi trybami wykorzystującymi możliwości podów.

**Kodowanie kolorów (3-bit RGB):** `1`=Czerwony, `2`=Zielony, `3`=Żółty, `4`=Niebieski, `5`=Magenta, `6`=Cyjan, `7`=Biały.

---

## 1. Gry Singleplayer (6 trybów)

### 1.1. ⚡ Reflex Strike (`MODE = 1`)
- Klasyczny trening szybkości na czas (60 s, 6 podów, Czerwony `0x01`, `FLAG_NO_REPEAT = 0x08`).
- Brak powtórzeń tego samego poda 2× pod rząd wymusza ciągły ruch.

### 1.2. 🎯 Go / No-Go — Pułapka (`MODE = 1`, `FLAG_DECOY`)
- Trening hamowania reakcji (60 s, 6 podów, `COLORS = 0x12`: cel Zielony, pułapka Czerwona, `FLAGS = 0x18`).
- ~70% zapaleń to cel (`+1 pkt`), ~30% to pułapka (zignorowanie = OK, uderzenie = `BLE_FOUL` i **`-2 pkt`**).

### 1.3. 🏃 Baza Sprint (`MODE = 3` — `MODE_HOME_BASE`)
- Trening wahadłowy / zwinnościowy (60 s, 5 podów, `COLORS = 0x62`: cel Zielony, baza Cyjan).
- Pod #1 (Master) jest stałą bazą. Gracz naprzemiennie uderza losowy cel i wraca do bazy.

### 1.4. 🔥 Turbo Przetrwanie (`MODE = 5` — `MODE_SPEED_RAMP`)
- Gra bez limitu czasu z 3 życiami (`SCORE_LIM = 3`, startowy `TIMEOUT = 1500 ms`, Magenta `0x05`, `FLAG_NO_REPEAT`).
- Każde trafienie przyspiesza czas świecenia i przerwy o 5% (do min. 350 ms). 3 pudła kończą grę.

### 1.5. 🏋️ Iron Man (`MODE = 1`, `FLAG_MISS_PENALTY`)
- Maraton celności do 50 punktów (`SCORE_LIM = 50`, 4 pody, Żółty `0x03`, `FLAGS = 0x09`).
- Każde pudło odejmuje 1 punkt (wynik synchronizowany bezpośrednio z Mastera).

### 1.6. 🧠 Simon Says (`MODE = 2` — `MODE_SEQUENCE`)
- Pamięć absolutna (4 pody, Niebieski `0x04`, pokaz 1200 ms).
- Master pokazuje rosnącą sekwencję, następnie zapala wszystkie pody — po trafieniu pod chwilowo gaśnie i wraca do gry, dzięki czemu sekwencje z powtarzającymi się podami działają bez zawieszeń.

---

## 2. Gry Multiplayer (3 tryby)

### 2.1. 🌈 Wyścig Kolorów (`MODE = 6` — `MODE_COLOR_PARTY`)
- Gra dla **2 do 6 graczy** (minimalna liczba podów = wybrana liczba graczy).
- Każdy gracz otrzymuje unikalny kolor: `G1`=Czerwony, `G2`=Zielony, `G3`=Niebieski, `G4`=Żółty, `G5`=Magenta, `G6`=Cyjan.
- Parametry: liczba graczy (`COLORS = 2..6`), liczba podów (`≥ liczba graczy`), czas gry (`TIME_LIM`), czas świecenia koloru (`TIMEOUT`, np. `1.0–5.0 s`).
- Pody wyświetlają kolory graczy do momentu trafienia lub upływu ustawionego czasu, po czym losowo przeskakują na kolejne wolne pody. Wygrywa gracz z największą liczbą trafień swojego koloru.

### 2.2. ⚔️ Strefa 1v1 (`MODE = 4` — `MODE_DUEL_ZONES`)
- Prawdziwy pojedynek 1v1 na rozłącznych strefach (min. 4 pody, 60 s, `COLORS = 0x41`: P1 Czerwony, P2 Niebieski, `FLAGS = 0x28`).
- Połowa podów należy do Gracza 1, druga połowa do Gracza 2. Każdy gracz ma własny niezależny pod aktywny w swojej strefie i osobne tempo.

### 2.3. 💥 Gorączka Duo (`MODE = 1`, `FLAG_MULTI_LIGHT | FLAG_MULTIPLAYER`)
- Whack-a-Mole dla 2 graczy (min. 4 pody, 60 s, `COLORS = 0x65`: P1 Magenta, P2 Cyjan, `FLAGS = 0x24`).
- Wiele podów świeci jednocześnie z indywidualnym safety timeoutem dla każdego poda i punktacją P1 vs P2 na żywo.
