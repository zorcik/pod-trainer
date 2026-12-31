# PodTrainer - Protokół Komunikacji Radiowej (NRF24L01+) i FreeRTOS

## 1. Konfiguracja Radiowa (maksymalny zasięg)
- Kanał RF: **`76`** (`2476 MHz`), prędkość: **`RF24_250KBPS`** (`-94 dBm` czułości), moc: **`RF24_PA_MAX`** (`0 dBm`), sprzętowe **`AutoAck = true`** (Enhanced ShockBurst), `setRetries(6, 15)` (`1750 µs × 15 prób`), `CRC 16-bit`, stały rozmiar pakietu **`6 B`**, zegar SPI `4 MHz`.
- **Master TX → Slave ID `N` (`2–16`):** unikalny adres unicast `{0x10 + N, 0x35, 0xF0, 0xD3, 0xE7}` ze sprzętowym ACK + 1 dodatkowe ponowienie po 2 ms.
- **Slave TX → Master RX:** `{0x01, 0x35, 0xF0, 0xD3, 0xE7}` ze sprzętowym ACK + do 2 ponowień z losowym jitterem `2–5 ms`.
- **Deduplikacja (`seqId`):** oba kierunki używają pola `seqId` (`1–255`), eliminując podwójne naliczanie zdarzeń.

## 2. Format Pakietu: Master → Slave (`MasterPacket`, 6 bajtów, packed, LE)
| Bajt | Zmienna | Typ | Opis |
| :--- | :--- | :--- | :--- |
| 0 | `seqId` | `uint8_t` | Numer sekwencyjny komendy (`1–255`) |
| 1 | `cmdId` | `uint8_t` | `10` = PING, `11` = LIGHT, `12` = OFF |
| 2 | `targetId` | `uint8_t` | `0` = Broadcast, `1` = Master, `2–16` = Slave |
| 3 | `color` | `uint8_t` | Maska bitowa koloru (Bit 0=R, 1=G, 2=B). `0` = wyłączony |
| 4–5 | `onTime` | `uint16_t` | Czas świecenia w ms (`0` = czeka bez timeoutu) |

## 3. Format Pakietu: Slave → Master (`SlavePacket`, 6 bajtów, packed, LE)
| Bajt | Zmienna | Typ | Opis |
| :--- | :--- | :--- | :--- |
| 0 | `seqId` | `uint8_t` | Echo `seqId` z komendy `CMD_LIGHT` |
| 1 | `eventId` | `uint8_t` | `21` = HIT, `22` = MISS |
| 2 | `slaveId` | `uint8_t` | ID poda nadającego (`1–16`) |
| 3–4 | `reactionTime` | `uint16_t` | Czas reakcji w ms zmierzony lokalnie przez pod |
| 5 | `reserved` | `uint8_t` | Wyrównanie do stałych 6 bajtów (`0`) |
