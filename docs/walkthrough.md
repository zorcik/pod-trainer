# PodTrainer Firmware — Walkthrough

## Wygenerowane pliki

### [pod_master.ino](file:///c:/xampp/htdocs/work/training-pod-capacitor/arduino/pod_master.ino) (~620 linii)

Firmware Mastera oparty na FreeRTOS z 3 zadaniami i 4 kolejkami:

| Zadanie | Priorytet | Stos | Rola |
|---------|-----------|------|------|
| `taskNrf` | 2 | 2048B | Obsługa NRF24 TX/RX (half-duplex, 1 zadanie) |
| `taskLocalPod` | 2 | 2048B | Wirtualizacja Mastera jako Pod ID=1 |
| `taskGameEngine` | 1 | 4096B | Maszyna stanów gry, 3 tryby |

| Kolejka | Rozmiar | Typ elementu | Kierunek |
|---------|---------|-------------|----------|
| `xQueueBleRx` | 4 | `GameSchema` (16B) | BLE callback → Game Engine |
| `xQueueNrfTx` | 16 | `MasterPacket` (5B) | Game Engine → NRF TX |
| `xQueueGameEvents` | 16 | `SlavePacket` (4B) | NRF RX + lokalny ISR → Game Engine |
| `xQueueLocalCmd` | 4 | `MasterPacket` (5B) | Game Engine → lokalny handler poda |

**Zaimplementowane tryby gry:**
- **MODE 1 (Random Strike)** — losowe zapalanie z obsługą multi-light i multiplayer
- **MODE 2 (Sequence / Simon Says)** — faza pokazu + faza odtwarzania z pamięci
- **MODE 3 (Tug of War)** — turowe przeciąganie kursora na linii podów

---

### [pod_slave.ino](file:///c:/xampp/htdocs/work/training-pod-capacitor/arduino/pod_slave.ino) (~260 linii)

Prosty firmware bez FreeRTOS. WiFi/BLE wyłączone. Nieblokująca pętla `loop()`:

```
IDLE ──CMD_LIGHT──→ ACTIVE ──HIT/MISS/OFF──→ IDLE
```

Rozproszony pomiar czasu: `reaction = millis() - lightStartMs`.

---

## Kluczowe decyzje projektowe

1. **Wirtualizacja Mastera (ID=1)**: `sendToPod()` kieruje pakiety do `xQueueLocalCmd` (ID=1) lub `xQueueNrfTx` (ID 2-16) — identyczny format `MasterPacket`. `taskLocalPod` generuje `SlavePacket` do `xQueueGameEvents`, nieodróżnialny od zdalnego Slave'a.

2. **NRF24 half-duplex**: Jedno zadanie (`taskNrf`) obsługuje TX i RX, eliminując problemy ze współbieżnym dostępem do SPI.

3. **Brak ACK**: `radio.setAutoAck(false)` — kompensowane potrójną retransmisją na Slave'ach i safety timeout (gameTimeout + 2s) na Masterze.

4. **ISR przycisku**: Minimalny handler `IRAM_ATTR` ustawia flagę `volatile bool`. Brak wywołań kolejek z ISR — taskLocalPod odpytuje flagę.

5. **Endianness BLE**: Game Schema (App→Master) = **little-endian** (`memcpy` do packed struct). Notyfikacje (Master→App) = **big-endian** (`TIME_H, TIME_L` — ręczny swap bajtów).

## Weryfikacja struktur vs. payloady dokumentacji

Zweryfikowane z [doc 05](file:///c:/xampp/htdocs/work/training-pod-capacitor/docs/05_Game_Scenarios.md):

| Scenariusz | Payload z doc | Dekodowanie struct | Status |
|------------|---------------|-------------------|--------|
| Boxing Training (1.1) | `0x11,0x01,0x3F,0x00,...` | mode=1, pods=0x003F (1-6), timeLim=60s | ✅ |
| Iron Man (1.2) | `0x11,0x01,0x0F,0x00,...,0x03,0x01` | scoreLim=100, colors=0x03 (żółty), flags=0x01 | ✅ |
| Simon Says (1.3) | `0x11,0x02,...` | mode=2, timeout=2000ms | ✅ |
| Color Clash (2.1) | `...,0x41,0x02` | colors=0x41 → P1:Red, P2:Blue, flags=FOUL | ✅ |
| Tug of War (2.2) | `0x11,0x03,...,0x21,0x00` | mode=3, timeout=0 (∞), colors=P1:Red, P2:Green | ✅ |
| Whack-a-Mole (2.3) | `...,0x65,0x04` | colors=0x65 → P1:Magenta, P2:Cyan, flags=MULTI | ✅ |
