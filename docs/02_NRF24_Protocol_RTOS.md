# PodTrainer - Protokół Komunikacji Radiowej (v2.0) i FreeRTOS

## 1. Założenia Architektury
- **FreeRTOS na Masterze:** 3 zadania (`taskNrf` 4096 B, `taskLocalPod` 4096 B, `taskGameEngine` 6144 B) + 4 kolejki (`xQueueBleRx`, `xQueueNrfTx`, `xQueueGameEvents`, `xQueueLocalCmd`).
- **Wirtualizacja Mastera:** Master steruje własną diodą i przyciskiem (`ID=1`) tym samym formatem `MasterPacket` / `SlavePacket` przez `xQueueLocalCmd` i `xQueueGameEvents`.
- **Rozproszony pomiar czasu:** Slave uruchamia lokalny timer po odebraniu `CMD_LIGHT` i odsyła gotowy czas reakcji w ms.
- **Deduplikacja pakietów (`seqId`):** Ponieważ NRF24 działa bez `AutoAck` (broadcast + retransmisje 2x Master→Slave i 3x Slave→Master), każdy pakiet posiada numer sekwencyjny `seqId` (1..255).
  - Slave ignoruje zduplikowane komendy o tym samym `seqId`.
  - Slave w odpowiedzi odsyła `seqId` komendy `CMD_LIGHT`, a Master akceptuje wyłącznie pierwszą odpowiedź pasującą do aktywnego `podExpectedSeq[slaveId]`.

## 2. Topologia NRF24L01
- Kanał RF: `108`, prędkość: `1 Mbps`, `RF24_PA_MAX`, `AutoAck = false`, `DynamicPayloads = true`.
- **Master TX → Slave RX:** `{0xF0, 0xF0, 0xF0, 0xF0, 0xA1}` (filtracja po `TARGET_ID`: `0` = broadcast, `2–16` = konkretny Slave).
- **Slave TX → Master RX:** `{0xF0, 0xF0, 0xF0, 0xF0, 0xB1}` (losowy jitter 200–500 µs między retransmisjami ogranicza kolizje).

## 3. Format Pakietu: Master → Slave (`MasterPacket`, 6 bajtów, packed, LE)
| Bajt | Zmienna | Typ | Opis |
| :--- | :--- | :--- | :--- |
| 0 | `seqId` | `uint8_t` | Numer sekwencyjny komendy (`1–255`) do deduplikacji |
| 1 | `cmdId` | `uint8_t` | `10` = PING, `11` = LIGHT, `12` = OFF |
| 2 | `targetId` | `uint8_t` | `0` = Broadcast, `1` = Master, `2–16` = Slave |
| 3 | `color` | `uint8_t` | Maska bitowa koloru (Bit 0=R, 1=G, 2=B). `0` = wyłączony |
| 4–5 | `onTime` | `uint16_t` | Czas świecenia w ms (`0` = czeka bez timeoutu) |

## 4. Format Pakietu: Slave → Master (`SlavePacket`, 5 bajtów, packed, LE)
| Bajt | Zmienna | Typ | Opis |
| :--- | :--- | :--- | :--- |
| 0 | `seqId` | `uint8_t` | Echo `seqId` z komendy `CMD_LIGHT` |
| 1 | `eventId` | `uint8_t` | `21` = HIT, `22` = MISS |
| 2 | `slaveId` | `uint8_t` | ID poda nadającego (`1–16`) |
| 3–4 | `reactionTime` | `uint16_t` | Czas reakcji w ms zmierzony lokalnie przez pod |
