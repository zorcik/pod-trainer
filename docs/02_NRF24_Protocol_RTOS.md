# PodTrainer - Protokół Komunikacji Radiowej (v3.0 — ESP-NOW) i FreeRTOS

## 1. Założenia Architektury
- **Wbudowane radio ESP32-C3 (ESP-NOW):** brak zewnętrznego modułu NRF24L01 i brak zewnętrznych bibliotek (`WiFi.h` + `esp_now.h` + `esp_wifi.h` z ESP32 Arduino Core).
- **Współistnienie BLE + ESP-NOW na Masterze:**
  - Master inicjalizuje `WiFi.mode(WIFI_STA)` i `esp_now_init()` przed `BLEDevice::init()`, z `WIFI_PS_MIN_MODEM` oraz mocą `WIFI_POWER_15dBm` na kanale WiFi **`6`** (`2437 MHz`).
  - Slave nie używa BLE i pracuje w trybie `WIFI_PS_NONE` (odbiornik stale aktywny, opóźnienie < 1 ms).
- **Zero parowania adresów MAC:** komunikacja wykorzystuje adres broadcast `FF:FF:FF:FF:FF:FF`, filtrowany nagłówkiem `magic = 0x5054` (`"PT"`), typem pakietu (`pktType`) i `targetId`, z deduplikacją po `seqId` (`1..255`).
- **Retransmisje dla współistnienia z BLE:**
  - Master → Slave: 3× co `8 ms` (`taskRadio`).
  - Slave → Master: 4× z losowym odstępem `10–20 ms`.

## 2. Format Pakietu: Master → Slave (`MasterPacket`, 9 bajtów, packed, LE)
| Bajt | Zmienna | Typ | Opis |
| :--- | :--- | :--- | :--- |
| 0–1 | `magic` | `uint16_t` | `0x5054` (`"PT"`) |
| 2 | `pktType` | `uint8_t` | `0xA1` (Master → Slave) |
| 3 | `seqId` | `uint8_t` | Numer sekwencyjny komendy (`1–255`) do deduplikacji |
| 4 | `cmdId` | `uint8_t` | `10` = PING, `11` = LIGHT, `12` = OFF |
| 5 | `targetId` | `uint8_t` | `0` = Broadcast, `1` = Master, `2–16` = Slave |
| 6 | `color` | `uint8_t` | Maska bitowa koloru (Bit 0=R, 1=G, 2=B). `0` = wyłączony |
| 7–8 | `onTime` | `uint16_t` | Czas świecenia w ms (`0` = czeka bez timeoutu) |

## 3. Format Pakietu: Slave → Master (`SlavePacket`, 8 bajtów, packed, LE)
| Bajt | Zmienna | Typ | Opis |
| :--- | :--- | :--- | :--- |
| 0–1 | `magic` | `uint16_t` | `0x5054` (`"PT"`) |
| 2 | `pktType` | `uint8_t` | `0xB1` (Slave → Master) |
| 3 | `seqId` | `uint8_t` | Echo `seqId` z `CMD_LIGHT` (`0` = pakiet testowy przy starcie) |
| 4 | `eventId` | `uint8_t` | `21` = HIT, `22` = MISS |
| 5 | `slaveId` | `uint8_t` | ID poda nadającego (`1–16`) |
| 6–7 | `reactionTime` | `uint16_t` | Czas reakcji w ms zmierzony lokalnie przez pod |
