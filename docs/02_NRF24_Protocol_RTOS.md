# PodTrainer - Protokół Komunikacji Radiowej i FreeRTOS

## 1. Założenia Architektury (Rozwiązanie Wąskiego Gardła)
Aby zapobiec blokowaniu Mastera (obsługującego jednocześnie BLE, NRF24 i logikę gry), oprogramowanie opiera się na **FreeRTOS** (zadania i kolejki).
- **Wirtualizacja Mastera:** Master komunikuje się z "samym sobą" (własnym LED i przyciskiem) poprzez wewnętrzną kolejkę FreeRTOS `xQueue`, przesyłając pakiety o identycznej strukturze jak te wysyłane przez NRF24 do Slave'ów.
- **Rozproszony Pomiar Czasu:** Master wysyła jedynie komendę "Zapal". Slave po zapaleniu diody uruchamia sprzętowy timer. Po wciśnięciu przycisku przez gracza, Slave zatrzymuje timer i odsyła do Mastera gotowy wynik (czas reakcji w ms).

## 2. Topologia NRF24L01
- **Master TX:** Nadaje na jednym wspólnym adresie sieciowym. Każdy pakiet posiada nagłówek `TARGET_ID`. Slave ignoruje pakiety nieprzeznaczone dla niego.
- **Slave TX:** Nadaje na wspólnym adresie odbiorczym Mastera. Pakiet zwrotny zawsze zawiera `SLAVE_ID`.

## 3. Format Pakietu: Master -> Slave (Max 32 bajty)
| Bajt | Zmienna | Typ | Opis |
| :--- | :--- | :--- | :--- |
| 0 | `CMD_ID` | `uint8_t` | `10`=Identyfikacja, `11`=Zapal (Akcja z gry), `12`=Zgaś wszystko |
| 1 | `TARGET_ID` | `uint8_t` | Cel: `0` (Broadcast - do wszystkich), `2-16` (Konkretny Slave) |
| 2 | `COLOR` | `uint8_t` | Maska bitowa koloru (Bit 0=R, 1=G, 2=B). `0` = wyłączony. |
| 3-4 | `ON_TIME` | `uint16_t` | Czas (ms), po którym Slave automatycznie zgaśnie (brak reakcji) |

## 4. Format Pakietu: Slave -> Master (Event Payload)
| Bajt | Zmienna | Typ | Opis |
| :--- | :--- | :--- | :--- |
| 0 | `EVENT_ID` | `uint8_t` | `21` = HIT (Trafienie), `22` = MISS (Czas minął) |
| 1 | `SLAVE_ID` | `uint8_t` | Numer ID (2-16) urządzenia nadającego |
| 2-3 | `REACTION`| `uint16_t` | Czas reakcji zmierzony lokalnie przez Slave (w ms) |