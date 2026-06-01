# PodTrainer - Scenariusze Gier i Przykłady Payloadu (Game Schema)

Wszystkie konfiguracje gier przesyłane są do Mastera jako 16-bajtowa tablica `Uint8Array`.
**Zasada kodowania:** Wartości 16-bitowe (`uint16_t`) są kodowane jako Little-Endian (Bajt Młodszy, Bajt Starszy).
**Kolory (Kodowanie):** 1=Czerwony, 2=Zielony, 3=Żółty (R+G), 4=Niebieski, 5=Magenta (R+B), 6=Cyjan (G+B), 7=Biały. W trybie Multiplayer używamy 4 bitów na gracza (np. `0x41` = Gracz 1: Czerwony (1), Gracz 2: Niebieski (4)).

---

## 1. Gry Singleplayer (Jeden Gracz)

### 1.1. Trening Bokserski (Reflex Strike)
Podstawowy tryb treningu reakcji. Pody zapalają się jeden po drugim, a gracz ma wyznaczony czas rundy, aby "zgasić" jak najwięcej z nich.

* **Zasady:** Runda trwa 60 sekund. Używamy 6 podów. Kolor czerwony. Brak kar za ominięcie poda (po prostu tracisz szansę na punkt).
* **Trudność:** Czas świecenia to 1 sekunda (1000 ms).
* **Wartości logiczne:**
    * `MODE`: 1
    * `PODS`: `0x003F` (Pody 1 do 6)
    * `TIME_LIM`: 60 (`0x003C`)
    * `SCORE_LIM`: 0
    * `TIMEOUT`: 1000 ms (`0x03E8`)
    * `DEL_MIN`: 200 ms (`0x00C8`)
    * `DEL_MAX`: 800 ms (`0x0320`)
    * `COLORS`: `0x01` (Czerwony)
    * `FLAGS`: `0x00`
* **Payload BLE (16 bajtów):**
    `[0x11, 0x01, 0x3F, 0x00, 0x3C, 0x00, 0x00, 0x00, 0xE8, 0x03, 0xC8, 0x00, 0x20, 0x03, 0x01, 0x00]`

### 1.2. Maraton (Iron Man Endurance)
Gra na przetrwanie bez limitu czasu. Oparta na szybkości i bezbłędności.

* **Zasady:** Gra toczy się do momentu zdobycia 100 punktów. Używamy 4 podów. Kolor żółty. **Każde pudło (brak reakcji w czasie) zabiera punkt!**
* **Trudność:** Pody świecą się tylko przez 600 ms, a przerwy są ekstremalnie krótkie (100-300 ms).
* **Wartości logiczne:**
    * `MODE`: 1
    * `PODS`: `0x000F`
    * `TIME_LIM`: 0
    * `SCORE_LIM`: 100 (`0x0064`)
    * `TIMEOUT`: 600 ms (`0x0258`)
    * `DEL_MIN`: 100 ms (`0x0064`)
    * `DEL_MAX`: 300 ms (`0x012C`)
    * `COLORS`: `0x03` (Żółty)
    * `FLAGS`: `0x01` (Włączona flaga: minus punkt za MISS)
* **Payload BLE (16 bajtów):**
    `[0x11, 0x01, 0x0F, 0x00, 0x00, 0x00, 0x64, 0x00, 0x58, 0x02, 0x64, 0x00, 0x2C, 0x01, 0x03, 0x01]`

### 1.3. Pamięć Absolutna (Simon Says)
Trening pamięci mięśniowej i kognitywnej.

* **Zasady:** Master wyświetla sekwencję (zaczynając od 1 poda), po czym gracz musi ją odtworzyć. Z każdą rundą sekwencja rośnie.
* **Trudność:** Interwały są stałe. Pod świeci długo (2000 ms), by gracz miał czas na przypomnienie sobie wzoru.
* **Wartości logiczne:**
    * `MODE`: 2 (Silnik wchodzi w tryb sekwencji)
    * `PODS`: `0x000F` (4 pody)
    * `TIME_LIM`: 0
    * `SCORE_LIM`: 0
    * `TIMEOUT`: 2000 ms (`0x07D0`)
    * `DEL_MIN`: 500 ms (`0x01F4`)
    * `DEL_MAX`: 500 ms (`0x01F4`)
    * `COLORS`: `0x04` (Niebieski)
    * `FLAGS`: `0x00`
* **Payload BLE (16 bajtów):**
    `[0x11, 0x02, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0xD0, 0x07, 0xF4, 0x01, 0xF4, 0x01, 0x04, 0x00]`

---

## 2. Gry Multiplayer (Wielu Graczy)

### 2.1. Pojedynek Kolorów (Color Clash 1v1)
Rywalizacja na tym samym polu gry. Każdy gracz poluje na swój kolor.

* **Zasady:** Runda 90 sekund. 8 podów rozrzuconych na ziemi. Gracz 1 (Czerwony), Gracz 2 (Niebieski). Uderzenie własnego koloru dodaje punkt. **Uderzenie koloru przeciwnika (Foul) odejmuje punkt.**
* **Wartości logiczne:**
    * `MODE`: 1
    * `PODS`: `0x00FF` (8 podów)
    * `TIME_LIM`: 90 (`0x005A`)
    * `SCORE_LIM`: 0
    * `TIMEOUT`: 1200 ms (`0x04B0`)
    * `DEL_MIN`: 300 ms (`0x012C`)
    * `DEL_MAX`: 700 ms (`0x02BC`)
    * `COLORS`: `0x41` (Gracz 2: 4, Gracz 1: 1)
    * `FLAGS`: `0x02` (Włączona flaga: minus punkt za FOUL)
* **Payload BLE (16 bajtów):**
    `[0x11, 0x01, 0xFF, 0x00, 0x5A, 0x00, 0x00, 0x00, 0xB0, 0x04, 0x2C, 0x01, 0xBC, 0x02, 0x41, 0x02]`

### 2.2. Przeciąganie Liny (Tug of War)
Bezpośrednie starcie siłowe. Wymaga liniowego ułożenia podów.

* **Zasady:** Używamy 5 podów ułożonych w linii (`1-2-3-4-5`). Na środku zapala się pod. Gracze stoją po obu stronach. Kto pierwszy uderzy, przesuwa "światło" o jedną pozycję w stronę bazy przeciwnika. Gra kończy się, gdy światło dotrze na skrajny pod.
* **Trudność:** Brak limitów czasu. Pod świeci się, dopóki ktoś go nie uderzy.
* **Wartości logiczne:**
    * `MODE`: 3 (Silnik wchodzi w tryb przeciągania liny)
    * `PODS`: `0x001F` (5 podów)
    * `TIME_LIM`: 0
    * `SCORE_LIM`: 0 (Silnik kończy sam, gdy linia się skończy)
    * `TIMEOUT`: 0 (Czeka w nieskończoność na uderzenie)
    * `DEL_MIN`: 0
    * `DEL_MAX`: 0
    * `COLORS`: `0x21` (Gracz 1: Czerwony, Gracz 2: Zielony)
    * `FLAGS`: `0x00`
* **Payload BLE (16 bajtów):**
    `[0x11, 0x03, 0x1F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0x00]`

### 2.3. Gorączka (Whack-a-Mole Duo)
Kooperacja lub rywalizacja w chaosie. Wiele podów zapala się w tym samym czasie.

* **Zasady:** 10 podów. Runda 60 sekund. W odróżnieniu od zwykłego trybu, tutaj na raz mogą się świecić np. 3-4 pody. Gracze muszą jak najszybciej czyścić pole ze swoich kolorów.
* **Wartości logiczne:**
    * `MODE`: 1
    * `PODS`: `0x03FF` (10 podów)
    * `TIME_LIM`: 60 (`0x003C`)
    * `SCORE_LIM`: 0
    * `TIMEOUT`: 1500 ms (`0x05DC`)
    * `DEL_MIN`: 100 ms (`0x0064`)
    * `DEL_MAX`: 400 ms (`0x0190`)
    * `COLORS`: `0x65` (Gracz 1: Magenta, Gracz 2: Cyjan)
    * `FLAGS`: `0x04` (Włączona flaga: Pozwól na jednoczesne świecenie wielu podów)
* **Payload BLE (16 bajtów):**
    `[0x11, 0x01, 0xFF, 0x03, 0x3C, 0x00, 0x00, 0x00, 0xDC, 0x05, 0x64, 0x00, 0x90, 0x01, 0x65, 0x04]`