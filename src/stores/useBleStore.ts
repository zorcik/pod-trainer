/**
 * useBleStore.ts — Pinia Store: zarządzanie cyklem życia Bluetooth i liczbą podów
 */

import { defineStore } from 'pinia';
import { ref, computed, watch } from 'vue';
import BLEService, { type ScanResult } from '../services/BLEService';

const STORAGE_POD_COUNT_KEY = 'podtrainer_pod_count';

function loadSavedPodCount(): number {
  try {
    const raw = localStorage.getItem(STORAGE_POD_COUNT_KEY);
    const parsed = raw ? parseInt(raw, 10) : 6;
    if (!Number.isNaN(parsed) && parsed >= 2 && parsed <= 16) {
      return parsed;
    }
  } catch {
    // localStorage może być niedostępny w trybie prywatnym
  }
  return 6;
}

export const useBleStore = defineStore('ble', () => {
  const deviceId = ref<string | null>(null);
  const deviceName = ref('');
  const isConnected = ref(false);
  const isScanning = ref(false);
  const scanResults = ref<ScanResult[]>([]);
  const lastError = ref('');

  /** Globalna liczba skonfigurowanych podów (wspólna dla SetupView i DashboardView) */
  const configuredPodCount = ref<number>(loadSavedPodCount());

  watch(configuredPodCount, (val) => {
    const clamped = Math.min(16, Math.max(2, Math.round(val)));
    if (clamped !== val) {
      configuredPodCount.value = clamped;
      return;
    }
    try {
      localStorage.setItem(STORAGE_POD_COUNT_KEY, String(clamped));
    } catch {
      // ignoruj błąd zapisu
    }
  });

  const disconnectCallbacks = new Set<(deviceId: string) => void>();

  const connectionStatus = computed<'connected' | 'scanning' | 'disconnected'>(() => {
    if (isConnected.value) return 'connected';
    if (isScanning.value) return 'scanning';
    return 'disconnected';
  });

  function clearError(): void {
    lastError.value = '';
  }

  function onUnexpectedDisconnect(cb: (disconnectedId: string) => void): () => void {
    disconnectCallbacks.add(cb);
    return () => disconnectCallbacks.delete(cb);
  }

  async function startScan(): Promise<void> {
    if (isScanning.value) return;
    isScanning.value = true;
    scanResults.value = [];
    lastError.value = '';

    try {
      const results = await BLEService.scan(5000, (found) => {
        if (!scanResults.value.some((r) => r.device.deviceId === found.device.deviceId)) {
          scanResults.value.push(found);
        }
      });
      scanResults.value = results;
    } catch (error: unknown) {
      const msg = error instanceof Error ? error.message : String(error);
      console.error('[BLE Store] Błąd skanowania:', error);
      lastError.value = `Nie udało się uruchomić skanowania BLE (${msg}). Sprawdź, czy Bluetooth jest włączony.`;
    } finally {
      isScanning.value = false;
    }
  }

  async function connectToDevice(device: { deviceId: string; name?: string }): Promise<void> {
    lastError.value = '';
    try {
      await BLEService.connect(device.deviceId, handleDisconnect);
      deviceId.value = device.deviceId;
      deviceName.value = device.name || 'PodTrainer';
      isConnected.value = true;
    } catch (error: unknown) {
      const msg = error instanceof Error ? error.message : String(error);
      console.error('[BLE Store] Błąd łączenia:', error);
      lastError.value = `Błąd połączenia z ${device.name || 'PodTrainer'}: ${msg}`;
      throw error;
    }
  }

  async function disconnect(): Promise<void> {
    const id = deviceId.value;
    if (!id) return;

    await BLEService.stopNotifications(id);
    await BLEService.disconnect(id);
    resetState();
  }

  function handleDisconnect(disconnectedId: string): void {
    console.warn('[BLE Store] Utrata połączenia:', disconnectedId);
    const wasConnected = isConnected.value;
    resetState();
    if (wasConnected) {
      lastError.value = 'Utracono połączenie Bluetooth z Masterem.';
      for (const cb of disconnectCallbacks) {
        cb(disconnectedId);
      }
    }
  }

  function resetState(): void {
    deviceId.value = null;
    deviceName.value = '';
    isConnected.value = false;
  }

  async function sendGameSchema(schema: Uint8Array): Promise<void> {
    if (!deviceId.value) throw new Error('Brak połączenia BLE');
    await BLEService.write(deviceId.value, schema);
  }

  async function sendPing(podsMask: number): Promise<void> {
    if (!deviceId.value) throw new Error('Brak połączenia BLE');
    const buffer = new ArrayBuffer(16);
    const view = new DataView(buffer);
    view.setUint8(0, 0x10);
    view.setUint16(2, podsMask & 0xffff, true);
    await BLEService.write(deviceId.value, new Uint8Array(buffer));
  }

  async function sendStop(): Promise<void> {
    if (!deviceId.value) throw new Error('Brak połączenia BLE');
    const buffer = new ArrayBuffer(16);
    const view = new DataView(buffer);
    view.setUint8(0, 0x12);
    await BLEService.write(deviceId.value, new Uint8Array(buffer));
  }

  /**
   * Wyślij komendę testu koloru LED (CMD 0x13).
   * @param podId 0 = wszystkie pody, 1 = Master, 2..16 = konkretny Slave
   * @param colorMask 0 = Zgaś, 1..7 = maska RGB (bit0=R, bit1=G, bit2=B)
   * @param timeoutMs 0 = świeci do wyłączenia/wciśnięcia przycisku, >0 = auto-off po ms
   */
  async function sendColorTest(
    podId: number,
    colorMask: number,
    timeoutMs = 0
  ): Promise<void> {
    if (!deviceId.value) throw new Error('Brak połączenia BLE');
    const buffer = new ArrayBuffer(16);
    const view = new DataView(buffer);
    view.setUint8(0, 0x13); // BLE_CMD_TEST_LED
    view.setUint8(1, Math.max(0, Math.min(16, Math.round(podId))));
    view.setUint16(8, Math.max(0, Math.min(65535, Math.round(timeoutMs))), true);
    view.setUint8(14, colorMask & 0x07);
    await BLEService.write(deviceId.value, new Uint8Array(buffer));
  }

  async function startNotifications(callback: (dataView: DataView) => void): Promise<void> {
    if (!deviceId.value) throw new Error('Brak połączenia BLE');
    await BLEService.startNotifications(deviceId.value, callback);
  }

  async function stopNotifications(): Promise<void> {
    if (!deviceId.value) return;
    await BLEService.stopNotifications(deviceId.value);
  }

  return {
    deviceId,
    deviceName,
    isConnected,
    isScanning,
    scanResults,
    lastError,
    configuredPodCount,
    connectionStatus,
    clearError,
    onUnexpectedDisconnect,
    startScan,
    connectToDevice,
    disconnect,
    sendGameSchema,
    sendPing,
    sendStop,
    sendColorTest,
    startNotifications,
    stopNotifications,
  };
});
