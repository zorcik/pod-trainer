<script setup>
/**
 * SetupView.vue — Ekran konfiguracji BLE i testowania hardware'u
 *
 * Cel (doc 06, sekcja 2.1):
 *   - Skanowanie urządzeń BLE PodTrainer
 *   - Łączenie z Masterem
 *   - Test podów (Ping — fizyczne miganie)
 *   - Suwak liczby aktywnych podów
 *
 * Cały stan zarządzany przez useBleStore (Pinia).
 */
import { ref } from 'vue';
import { useBleStore } from '../stores/useBleStore.js';
import {
  MagnifyingGlassIcon,
  SignalIcon,
  XMarkIcon,
} from '@heroicons/vue/24/outline';

const bleStore = useBleStore();

/** Liczba podów do testu Ping (suwak) */
const podCount = ref(6);

/** Flaga łączenia (animacja na przycisku "Połącz") */
const isConnecting = ref(false);

/**
 * Rozpocznij skanowanie BLE.
 * Wyniki trafiają do bleStore.scanResults.
 */
async function handleScan() {
  await bleStore.startScan();
}

/**
 * Połącz z wybranym urządzeniem.
 * @param {Object} scanResult — Element z bleStore.scanResults
 */
async function handleConnect(scanResult) {
  isConnecting.value = true;
  try {
    await bleStore.connectToDevice({
      deviceId: scanResult.device.deviceId,
      name: scanResult.localName || scanResult.device.name || 'PodTrainer',
    });
  } catch (e) {
    console.error('Błąd łączenia:', e);
  } finally {
    isConnecting.value = false;
  }
}

/**
 * Wyślij komendę Ping do podów.
 * Maska bitowa: (1 << podCount) - 1
 * np. 6 podów → bity 0-5 → 0x3F
 */
async function handlePing() {
  const mask = (1 << podCount.value) - 1;
  try {
    await bleStore.sendPing(mask);
  } catch (e) {
    console.error('Błąd pinga:', e);
  }
}

/** Rozłącz z bieżącym urządzeniem */
async function handleDisconnect() {
  await bleStore.disconnect();
}
</script>

<template>
  <div class="p-4 flex flex-col gap-5 max-w-lg mx-auto">

    <!-- ═══ Header ═══ -->
    <div class="animate-fade-in-up">
      <h2 class="text-2xl font-extrabold tracking-tight">Połączenie</h2>
      <p class="text-sm opacity-50 mt-1">Skonfiguruj sieć BLE i przetestuj pody</p>
    </div>

    <!-- ═══════════════════════════════════════════ -->
    <!-- STAN: PODŁĄCZONY                           -->
    <!-- ═══════════════════════════════════════════ -->
    <template v-if="bleStore.isConnected">

      <!-- Karta połączenia -->
      <div class="card bg-base-200 shadow-xl animate-scale-in">
        <div class="card-body gap-5">

          <!-- Badge "Połączono" -->
          <div class="flex items-center justify-between">
            <div class="badge badge-success gap-2 py-3 px-4 font-semibold">
              <SignalIcon class="h-4 w-4" />
              Połączono: {{ bleStore.deviceName }}
            </div>
            <button
              id="btn-disconnect"
              class="btn btn-ghost btn-sm text-error"
              @click="handleDisconnect"
            >
              <XMarkIcon class="h-5 w-5" />
            </button>
          </div>

          <div class="divider my-0"></div>

          <!-- Suwak liczby podów -->
          <div>
            <label class="label">
              <span class="text-sm font-medium">Aktywne pody</span>
              <span class="text-sm font-bold text-primary">{{ podCount }}</span>
            </label>
            <input
              id="range-pod-count"
              type="range"
              :min="3"
              :max="16"
              v-model.number="podCount"
              class="range range-primary range-sm"
              :step="1"
            />
            <div class="flex justify-between text-[10px] text-base-content/40 px-1 mt-1">
              <span>3</span>
              <span>6</span>
              <span>10</span>
              <span>13</span>
              <span>16</span>
            </div>
          </div>

          <!-- Przyciski akcji -->
          <button
            id="btn-ping"
            class="btn btn-accent w-full"
            @click="handlePing"
          >
            <SignalIcon class="h-5 w-5" />
            Testuj Pody (Ping)
          </button>

        </div>
      </div>

      <!-- Informacja -->
      <div class="text-center text-xs opacity-40 mt-2">
        Ping spowoduje miganie {{ podCount }} podów na potwierdzenie połączenia
      </div>

    </template>

    <!-- ═══════════════════════════════════════════ -->
    <!-- STAN: NIEPODŁĄCZONY                         -->
    <!-- ═══════════════════════════════════════════ -->
    <template v-else>

      <!-- Przycisk skanowania -->
      <button
        id="btn-scan"
        class="btn btn-primary w-full h-14 text-base animate-fade-in-up"
        :disabled="bleStore.isScanning"
        @click="handleScan"
      >
        <span v-if="bleStore.isScanning" class="loading loading-spinner loading-md"></span>
        <MagnifyingGlassIcon v-else class="h-5 w-5" />
        {{ bleStore.isScanning ? 'Skanowanie...' : 'Skanuj Pody' }}
      </button>

      <!-- Info pod skanowaniem -->
      <p
        v-if="!bleStore.isScanning && bleStore.scanResults.length === 0"
        class="text-center text-sm opacity-40 animate-fade-in-up delay-100"
      >
        Naciśnij przycisk, aby wyszukać urządzenia PodTrainer w pobliżu
      </p>

      <!-- Lista znalezionych urządzeń -->
      <div class="flex flex-col gap-3">
        <div
          v-for="(result, index) in bleStore.scanResults"
          :key="result.device.deviceId"
          class="card bg-base-200 shadow-lg animate-scale-in"
          :style="{ animationDelay: `${index * 80}ms` }"
        >
          <div class="card-body p-4">
            <div class="flex items-center justify-between">
              <div>
                <div class="font-bold text-base">
                  {{ result.localName || result.device.name || 'PodTrainer' }}
                </div>
                <div class="text-xs opacity-40 font-mono mt-0.5">
                  {{ result.device.deviceId.substring(0, 17) }}...
                </div>
                <div class="text-xs mt-1">
                  <span class="opacity-50">Sygnał:</span>
                  <span
                    class="font-semibold ml-1"
                    :class="result.rssi > -60 ? 'text-success' : result.rssi > -80 ? 'text-warning' : 'text-error'"
                  >
                    {{ result.rssi }} dBm
                  </span>
                </div>
              </div>

              <button
                class="btn btn-primary btn-sm"
                :class="{ 'btn-disabled': isConnecting }"
                @click="handleConnect(result)"
              >
                <span v-if="isConnecting" class="loading loading-spinner loading-xs"></span>
                {{ isConnecting ? '' : 'Połącz' }}
              </button>
            </div>
          </div>
        </div>
      </div>

    </template>
  </div>
</template>
