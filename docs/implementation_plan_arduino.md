# Firmware PodTrainer – ESP32-C3 (Master + Slave)

Firmware dla systemu treningu refleksu PodTrainer: dwa pliki `.ino` (Master i Slave) dla ESP32-C3 z komunikacją NRF24L01, BLE (Master) i FreeRTOS (Master).

## Proposed Changes

### Wspólne elementy obu plików

Oba pliki współdzielą:
- **Pinout** (doc 01): NRF24 na SPI (MISO=3, MOSI=4, SCK=2, CSN=8, CE=7), LED RGB (R=5, G=9, B=10), Switch (GPIO20, LOW-active, HW debounced)
- **Packed structs** dla pakietów NRF24:
  - `MasterPacket` (5 bajtów): `CMD_ID`, `TARGET_ID`, `COLOR`, `ON_TIME[2]`
  - `SlavePacket` (4 bajty): `EVENT_ID`, `SLAVE_ID`, `REACTION[2]`
- **Adresacja NRF24**: Jeden adres broadcast TX Mastera, jeden adres zwrotny RX Mastera
- **CMD_ID**: `10`=Ping, `11`=Light, `12`=Off
- **EVENT_ID**: `21`=HIT, `22`=MISS

---

### [NEW] [pod_master.ino](file:///c:/xampp/htdocs/work/training-pod-capacitor/arduino/pod_master.ino)

**Architektura FreeRTOS (4 taski + kolejki):**

| Task | Priorytet | Odpowiedzialność |
|------|-----------|-------------------|
| `taskBLE` | 1 | Obsługa stosu BLE – callback RX (zapis do `xQueueBleRx`), callback connect/disconnect |
| `taskNrfTx` | 2 | Konsument `xQueueNrfTx` – wysyła pakiety `MasterPacket` do Slave'ów przez NRF24 |
| `taskNrfRx` | 2 | Nasłuchuje NRF24 na pakiety `SlavePacket`, wpisuje do `xQueueGameEvents` |
| `taskGameEngine` | 3 (najwyższy) | Główna pętla gry – maszyna stanów, losowanie podów, timer, wysyłka wyników BLE |

**Kolejki FreeRTOS:**

| Kolejka | Typ elementu | Producent → Konsument |
|---------|-------------|----------------------|
| `xQueueBleRx` | `GameSchema` (16B) | BLE RX callback → Game Engine |
| `xQueueNrfTx` | `MasterPacket` (5B) | Game Engine → NRF TX task |
| `xQueueGameEvents` | `SlavePacket` (4B) | NRF RX task + lokalny ISR → Game Engine |
| `xQueueLocalCmd` | `MasterPacket` (5B) | Game Engine → lokalny handler (Master jako Pod) |

**Wirtualizacja Mastera (ID=1):**
- Game Engine wysyła pakiety do siebie przez `xQueueLocalCmd` w identycznym formacie jak do Slave'ów
- Dedykowany handler w `taskGameEngine` lub osobny lekki task obsługuje LED/Switch Mastera
- Switch ISR (GPIO20) generuje `SlavePacket` z `SLAVE_ID=1` i wpisuje do `xQueueGameEvents`

**BLE (NUS – Nordic UART Service):**
- Service UUID: `6E400001-B5A3-F393-E0A9-E50E24DCCA9E`
- RX (Write): `6E400002-...` – odbiera 16-bajtowy `GameSchema`
- TX (Notify): `6E400003-...` – wysyła 4-bajtowe notyfikacje (`0x20` GameOver, `0x21` Hit, `0x22` Miss)

**Game Engine – maszyna stanów:**
```
IDLE → (BLE CMD 0x11) → RUNNING → (limit czasu/punktów) → GAME_OVER → IDLE
                              ↑ (BLE CMD 0x12) → GAME_OVER
```

**Tryby gry (pole MODE):**

1. **MODE 1 – Random Strike**: Losowy pod z puli `ACTIVE_PODS`, losowy kolor z `COLORS`, losowy delay z `[DEL_MIN, DEL_MAX]`. Obsługa `FLAG_MULTI_LIGHT` (bit 2) – pozwala na jednoczesne świecenie wielu podów.
2. **MODE 2 – Sequence (Simon Says)**: Sekwencja rośnie co rundę. Master pokazuje sekwencję, gracz odtwarza. Błąd = Game Over.
3. **MODE 3 – Tug of War**: Liniowe pody, pozycja kursora, HIT przesuwa kursor. Dotarcie do krańca = Game Over.

**Multiplayer (COLORS byte):**
- Jeśli `COLORS > 0x07` → tryb multiplayer (dwa nibbla: lo=gracz1, hi=gracz2)
- Losowanie koloru gracza przy każdym zapaleniu

**FLAGS bitfield:**
- Bit 0: MISS odejmuje punkt
- Bit 1: FOUL (uderzenie cudzego koloru) odejmuje punkt  
- Bit 2: Wielokrotne jednoczesne świecenie podów

---

### [NEW] [pod_slave.ino](file:///c:/xampp/htdocs/work/training-pod-capacitor/arduino/pod_slave.ino)

**Prosta architektura bez FreeRTOS:**
- WiFi/BLE wyłączone na starcie (`WiFi.mode(WIFI_OFF)`, `btStop()`)
- Główna pętla: nasłuch NRF24 → filtracja `TARGET_ID` (broadcast 0 lub własne ID) → wykonanie komendy
- **CMD 10 (Ping)**: Mignięcie LED na potwierdzenie
- **CMD 11 (Light)**: Zapalenie LED, start timera `millis()`, oczekiwanie na przycisk lub timeout
- **CMD 12 (Off)**: Natychmiastowe zgaszenie LED
- **Pomiar reakcji**: `reactionTime = millis() - lightOnTimestamp`
- **Odpowiedź**: `SlavePacket` z `EVENT_ID=21` (HIT) + czas reakcji, lub `EVENT_ID=22` (MISS) + pełny timeout
- **ID Slave'a**: `#define SLAVE_ID 2` – zmieniane ręcznie przed flashowaniem każdego urządzenia

---

## Open Questions

> [!IMPORTANT]
> **ID Slave'a**: Dokumentacja mówi, że ID jest hardcoded. Przyjmuję `#define SLAVE_ID 2` z komentarzem by zmienić przed flashem. OK?

> [!IMPORTANT]  
> **NRF24 adresy pipe**: Dokumentacja nie podaje konkretnych adresów pipe. Przyjmuję stałe: `0xF0F0F0F0A1` (Master TX / Slave RX) i `0xF0F0F0F0B1` (Slave TX / Master RX). OK?

> [!NOTE]
> **Tryb Sequence (Simon Says)** i **Tug of War** to oddzielne maszyny stanów wewnątrz Game Engine. Zaimplementuję pełną logikę obu trybów.

> [!NOTE]
> **Multiplayer scoring** – w trybie Color Clash z flagą FOUL, Master musi śledzić który kolor jest przypisany danemu podowi i porównać z ID gracza. Przyjmuję uproszczenie: gracz jest identyfikowany przez kolor poda, który uderzył (nie ma fizycznej identyfikacji gracza).

## Verification Plan

### Manual Verification
- Kompilacja obu plików w Arduino IDE z ustawionym board ESP32-C3
- Weryfikacja zgodności struktur packed z formatami bajtów z dokumentacji (porównanie z payload examples z doc 05)
- Sprawdzenie poprawności operacji bitowych na maskach PODS i COLORS
