/**
 * BLEService.ts — Bezstanowy wrapper komunikacji Bluetooth Low Energy (v2.0)
 *
 * Opiera się na @capacitor-community/bluetooth-le.
 * UUID-y zgodne z pod_master.ino (Nordic UART Service — NUS).
 */

import {
  BleClient,
  numbersToDataView,
  type ScanResult,
} from '@capacitor-community/bluetooth-le';

export const SERVICE_UUID = '6E400001-B5A3-F393-E0A9-E50E24DCCA9E';
export const RX_CHARACTERISTIC_UUID = '6E400002-B5A3-F393-E0A9-E50E24DCCA9E';
export const TX_CHARACTERISTIC_UUID = '6E400003-B5A3-F393-E0A9-E50E24DCCA9E';

let initialized = false;
let activeScanTimer: ReturnType<typeof setTimeout> | null = null;

async function initialize(): Promise<void> {
  if (initialized) return;
  await BleClient.initialize({ androidNeverForLocation: true });
  initialized = true;
}

async function stopScan(): Promise<void> {
  if (activeScanTimer !== null) {
    clearTimeout(activeScanTimer);
    activeScanTimer = null;
  }
  try {
    await BleClient.stopLEScan();
  } catch (error) {
    console.warn('[BLE] stopLEScan warning:', error);
  }
}

function isPodTrainerDevice(result: ScanResult): boolean {
  const targetUuid = SERVICE_UUID.toLowerCase();
  const uuids = (result.uuids ?? []).map((u) => u.toLowerCase());
  if (uuids.includes(targetUuid)) return true;

  const name = (result.localName || result.device.name || '').toLowerCase();
  return name.includes('podtrainer');
}

async function scan(
  duration = 5000,
  onDeviceFound?: (result: ScanResult) => void
): Promise<ScanResult[]> {
  await initialize();
  const results: ScanResult[] = [];

  // Skanuj bez sztywnego sprzętowego filtra 128-bit UUID (część stosów BLE
  // umieszcza UUID lub nazwę w Scan Response) i filtruj programowo po UUID lub nazwie.
  await BleClient.requestLEScan({ allowDuplicates: true }, (result) => {
    if (!isPodTrainerDevice(result)) return;

    const existingIdx = results.findIndex(
      (r) => r.device.deviceId === result.device.deviceId
    );
    if (existingIdx === -1) {
      results.push(result);
      onDeviceFound?.(result);
    }
  });

  return new Promise<ScanResult[]>((resolve) => {
    activeScanTimer = setTimeout(async () => {
      activeScanTimer = null;
      await stopScan();
      resolve(results);
    }, duration);
  });
}

async function connect(
  deviceId: string,
  onDisconnect?: (disconnectedId: string) => void
): Promise<void> {
  await initialize();
  await BleClient.connect(deviceId, (disconnectedId) => {
    onDisconnect?.(disconnectedId);
  });
}

async function disconnect(deviceId: string): Promise<void> {
  try {
    await BleClient.disconnect(deviceId);
  } catch (error) {
    console.error('[BLE] Błąd rozłączania:', error);
  }
}

async function write(deviceId: string, data: Uint8Array): Promise<void> {
  const dataView = numbersToDataView(Array.from(data));
  await BleClient.write(deviceId, SERVICE_UUID, RX_CHARACTERISTIC_UUID, dataView);
}

async function startNotifications(
  deviceId: string,
  callback: (dataView: DataView) => void
): Promise<void> {
  await BleClient.startNotifications(
    deviceId,
    SERVICE_UUID,
    TX_CHARACTERISTIC_UUID,
    (dataView) => callback(dataView)
  );
}

async function stopNotifications(deviceId: string): Promise<void> {
  try {
    await BleClient.stopNotifications(
      deviceId,
      SERVICE_UUID,
      TX_CHARACTERISTIC_UUID
    );
  } catch (error) {
    console.warn('[BLE] Błąd zatrzymywania notyfikacji:', error);
  }
}

export type { ScanResult };

export default {
  initialize,
  scan,
  stopScan,
  connect,
  disconnect,
  write,
  startNotifications,
  stopNotifications,
  SERVICE_UUID,
  RX_CHARACTERISTIC_UUID,
  TX_CHARACTERISTIC_UUID,
};
