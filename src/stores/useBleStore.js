/**
 * useBleStore.js — Pinia Store: zarządzanie cyklem życia Bluetooth
 *
 * Odpowiada za:
 *   - Skanowanie urządzeń BLE (filtrowane po UUID serwisu PodTrainer)
 *   - Łączenie/rozłączanie z Masterem
 *   - Wysyłanie komend sterujących (Game Schema, Ping, Stop)
 *   - Śledzenie stanu połączenia (reaktywne)
 *
 * Wszystkie operacje BLE przechodzą przez BLEService.js (bezstanowy wrapper).
 */

import { defineStore } from 'pinia';
import { ref, computed } from 'vue';
import BLEService from '../services/BLEService.js';

export const useBleStore = defineStore('ble', () => {
  // ═══════════════════════════════════════════
  // STAN REAKTYWNY
  // ═══════════════════════════════════════════

  /** ID podłączonego urządzenia Master (null = niepodłączony) */
  const deviceId = ref(null);

  /** Wyświetlana nazwa urządzenia (np. "PodTrainer") */
  const deviceName = ref('');

  /** Czy jest aktywne połączenie BLE */
  const isConnected = ref(false);

  /** Czy trwa skanowanie urządzeń */
  const isScanning = ref(false);

  /** Lista znalezionych urządzeń z ostatniego skanu */
  const scanResults = ref([]);

  // ═══════════════════════════════════════════
  // GETTERY (computed)
  // ═══════════════════════════════════════════

  /** Status połączenia jako string (do wyświetlenia w UI) */
  const connectionStatus = computed(() => {
    if (isConnected.value) return 'connected';
    if (isScanning.value) return 'scanning';
    return 'disconnected';
  });

  // ═══════════════════════════════════════════
  // AKCJE
  // ═══════════════════════════════════════════

  /**
   * Rozpocznij skanowanie urządzeń BLE.
   * Skanuje przez 5 sekund, filtrując po UUID serwisu PodTrainer.
   * Wyniki trafiają do scanResults.
   */
  async function startScan() {
    isScanning.value = true;
    scanResults.value = [];

    try {
      const results = await BLEService.scan(5000);
      scanResults.value = results;
    } catch (error) {
      console.error('[BLE Store] Błąd skanowania:', error);
    } finally {
      isScanning.value = false;
    }
  }

  /**
   * Połącz z urządzeniem BLE (Masterem PodTrainer).
   * Po połączeniu ustawia deviceId i isConnected.
   * Rejestruje callback automatycznego rozłączenia.
   * @param {{ deviceId: string, name?: string }} device — Obiekt urządzenia
   */
  async function connectToDevice(device) {
    try {
      await BLEService.connect(device.deviceId, handleDisconnect);
      deviceId.value = device.deviceId;
      deviceName.value = device.name || 'PodTrainer';
      isConnected.value = true;
      console.log('[BLE Store] Połączono z:', device.deviceId);
    } catch (error) {
      console.error('[BLE Store] Błąd łączenia:', error);
      throw error;
    }
  }

  /**
   * Rozłącz z bieżącym urządzeniem.
   * Zatrzymuje notyfikacje, rozłącza BLE i resetuje stan.
   */
  async function disconnect() {
    if (!deviceId.value) return;

    try {
      await BLEService.stopNotifications(deviceId.value);
    } catch (_e) {
      /* ignoruj — notyfikacje mogły nie być aktywne */
    }

    await BLEService.disconnect(deviceId.value);
    resetState();
  }

  /**
   * Callback wywoływany automatycznie przy utracie połączenia BLE.
   * @param {string} disconnectedId — ID rozłączonego urządzenia
   */
  function handleDisconnect(disconnectedId) {
    console.warn('[BLE Store] Utrata połączenia:', disconnectedId);
    resetState();
  }

  /** Reset stanu połączenia do wartości początkowych. */
  function resetState() {
    deviceId.value = null;
    deviceName.value = '';
    isConnected.value = false;
  }

  /**
   * Wyślij Game Schema (16 bajtów Uint8Array) do Mastera.
   * Schema jest budowany przez useGameStore.buildGameSchema().
   * @param {Uint8Array} schema — 16-bajtowy payload gry
   */
  async function sendGameSchema(schema) {
    if (!deviceId.value) throw new Error('Brak połączenia BLE');
    await BLEService.write(deviceId.value, schema);
  }

  /**
   * Wyślij komendę Ping (CMD 0x10) z maską aktywnych podów.
   * Wybrane pody fizycznie zamigają na potwierdzenie.
   *
   * Format payloadu: [0x10, 0x00, PODS_LO, PODS_HI, ...reszta zer]
   *
   * @param {number} podsMask — 16-bitowa maska podów (bit0=ID1, bit15=ID16)
   */
  async function sendPing(podsMask) {
    if (!deviceId.value) throw new Error('Brak połączenia BLE');
    const buffer = new ArrayBuffer(16);
    const view = new DataView(buffer);
    view.setUint8(0, 0x10); // CMD = Ping
    view.setUint16(2, podsMask, true); // PODS, little-endian
    await BLEService.write(deviceId.value, new Uint8Array(buffer));
  }

  /**
   * Wyślij komendę Stop (CMD 0x12) — natychmiastowe zatrzymanie gry.
   * Format: [0x12, 0x00, ...reszta zer]
   */
  async function sendStop() {
    if (!deviceId.value) throw new Error('Brak połączenia BLE');
    const buffer = new ArrayBuffer(16);
    const view = new DataView(buffer);
    view.setUint8(0, 0x12); // CMD = Stop
    await BLEService.write(deviceId.value, new Uint8Array(buffer));
  }

  /**
   * Rozpocznij nasłuchiwanie notyfikacji BLE od Mastera.
   * Notyfikacje to 4-bajtowe pakiety: GameOver(0x20), Hit(0x21), Miss(0x22).
   * @param {Function} callback — Handler: (DataView) => void
   */
  async function startNotifications(callback) {
    if (!deviceId.value) throw new Error('Brak połączenia BLE');
    await BLEService.startNotifications(deviceId.value, callback);
  }

  /**
   * Zatrzymaj nasłuchiwanie notyfikacji BLE.
   */
  async function stopNotifications() {
    if (!deviceId.value) return;
    await BLEService.stopNotifications(deviceId.value);
  }

  return {
    // Stan
    deviceId,
    deviceName,
    isConnected,
    isScanning,
    scanResults,
    // Gettery
    connectionStatus,
    // Akcje
    startScan,
    connectToDevice,
    disconnect,
    sendGameSchema,
    sendPing,
    sendStop,
    startNotifications,
    stopNotifications,
  };
});
