/**
 * BLEService.js — Bezstanowy serwis komunikacji Bluetooth Low Energy
 *
 * Wrapper na @capacitor-community/bluetooth-le.
 * Cały stan (deviceId, isConnected) zarządzany przez useBleStore (Pinia).
 * Ten serwis udostępnia jedynie metody komunikacyjne.
 *
 * UUID-y zgodne z pod_master.ino (Nordic UART Service — NUS):
 *   Service:  6E400001-B5A3-F393-E0A9-E50E24DCCA9E
 *   RX (Write, App → Master): 6E400002-B5A3-F393-E0A9-E50E24DCCA9E
 *   TX (Notify, Master → App): 6E400003-B5A3-F393-E0A9-E50E24DCCA9E
 */

import { BleClient, numbersToDataView } from '@capacitor-community/bluetooth-le';

// ═══ UUID-y NUS — muszą pasować do firmware Mastera (pod_master.ino) ═══
export const SERVICE_UUID = '6E400001-B5A3-F393-E0A9-E50E24DCCA9E';
export const RX_CHARACTERISTIC_UUID = '6E400002-B5A3-F393-E0A9-E50E24DCCA9E';
export const TX_CHARACTERISTIC_UUID = '6E400003-B5A3-F393-E0A9-E50E24DCCA9E';

let initialized = false;

/**
 * Jednorazowa inicjalizacja klienta BLE.
 * Bezpieczna do wielokrotnego wywołania (idempotentna).
 */
async function initialize() {
  if (initialized) return;
  await BleClient.initialize({ androidNeverForLocation: true });
  initialized = true;
}

/**
 * Skanuj urządzenia BLE filtrując po UUID serwisu PodTrainer.
 * @param {number} duration — Czas skanowania w ms (domyślnie 5000)
 * @returns {Promise<Array>} Lista znalezionych urządzeń
 */
async function scan(duration = 5000) {
  await initialize();
  const results = [];

  await BleClient.requestLEScan(
    { services: [SERVICE_UUID] },
    (result) => {
      // Deduplikacja — to samo urządzenie może pojawić się wielokrotnie
      const exists = results.find(
        (r) => r.device.deviceId === result.device.deviceId
      );
      if (!exists) {
        results.push(result);
      }
    }
  );

  return new Promise((resolve) => {
    setTimeout(async () => {
      await BleClient.stopLEScan();
      resolve(results);
    }, duration);
  });
}

/**
 * Połącz z urządzeniem BLE (Masterem PodTrainer).
 * @param {string} deviceId — ID urządzenia
 * @param {Function} onDisconnect — Callback przy rozłączeniu
 */
async function connect(deviceId, onDisconnect) {
  await initialize();
  await BleClient.connect(deviceId, (disconnectedId) => {
    if (onDisconnect) onDisconnect(disconnectedId);
  });
}

/**
 * Rozłącz z urządzeniem BLE.
 * @param {string} deviceId — ID urządzenia
 */
async function disconnect(deviceId) {
  try {
    await BleClient.disconnect(deviceId);
  } catch (error) {
    console.error('[BLE] Błąd rozłączania:', error);
  }
}

/**
 * Wyślij dane do Mastera (zapis do charakterystyki RX).
 * Konwertuje Uint8Array → DataView wymagany przez API Capacitor BLE.
 * @param {string} deviceId — ID urządzenia
 * @param {Uint8Array} data — Tablica bajtów do wysłania (np. 16-bajtowy Game Schema)
 */
async function write(deviceId, data) {
  const dataView = numbersToDataView(Array.from(data));
  await BleClient.write(
    deviceId,
    SERVICE_UUID,
    RX_CHARACTERISTIC_UUID,
    dataView
  );
}

/**
 * Rozpocznij nasłuchiwanie notyfikacji BLE z Mastera (charakterystyka TX).
 *
 * Master wysyła 4-bajtowe notyfikacje:
 *   [0x20, 0x00, 0x00, 0x00] — Game Over
 *   [0x21, POD_ID, TIME_H, TIME_L] — Hit (trafienie + czas reakcji big-endian)
 *   [0x22, POD_ID, 0x00, 0x00] — Miss (pudło)
 *
 * @param {string} deviceId — ID urządzenia
 * @param {Function} callback — Handler: (DataView) => void
 */
async function startNotifications(deviceId, callback) {
  await BleClient.startNotifications(
    deviceId,
    SERVICE_UUID,
    TX_CHARACTERISTIC_UUID,
    (dataView) => {
      callback(dataView);
    }
  );
}

/**
 * Zatrzymaj nasłuchiwanie notyfikacji BLE.
 * @param {string} deviceId — ID urządzenia
 */
async function stopNotifications(deviceId) {
  try {
    await BleClient.stopNotifications(
      deviceId,
      SERVICE_UUID,
      TX_CHARACTERISTIC_UUID
    );
  } catch (error) {
    console.error('[BLE] Błąd zatrzymywania notyfikacji:', error);
  }
}

export default {
  initialize,
  scan,
  connect,
  disconnect,
  write,
  startNotifications,
  stopNotifications,
  SERVICE_UUID,
  RX_CHARACTERISTIC_UUID,
  TX_CHARACTERISTIC_UUID,
};