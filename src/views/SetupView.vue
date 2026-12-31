<script setup lang="ts">
import { ref } from 'vue';
import { useBleStore } from '../stores/useBleStore';
import type { ScanResult } from '../services/BLEService';
import {
  MagnifyingGlassIcon,
  SignalIcon,
  XMarkIcon,
  CheckCircleIcon,
  SwatchIcon,
} from '@heroicons/vue/24/outline';

const bleStore = useBleStore();

const connectingDeviceId = ref<string | null>(null);
const isPinging = ref(false);
const pingSuccess = ref(false);

// ═══ Test kolorów LED (pody 0..10) ═══
const testPodIds = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10];
const selectedTestPod = ref<number>(1);
const activeTestColor = ref<number | null>(null);
const isSendingColor = ref(false);

const TEST_COLORS = [
  { code: 1, name: 'Czerwony', dotClass: 'bg-red-500', ringClass: 'ring-red-500/60' },
  { code: 2, name: 'Zielony', dotClass: 'bg-green-500', ringClass: 'ring-green-500/60' },
  { code: 4, name: 'Niebieski', dotClass: 'bg-blue-500', ringClass: 'ring-blue-500/60' },
  { code: 3, name: 'Żółty', dotClass: 'bg-yellow-400', ringClass: 'ring-yellow-400/60' },
  { code: 5, name: 'Magenta', dotClass: 'bg-fuchsia-500', ringClass: 'ring-fuchsia-500/60' },
  { code: 6, name: 'Cyjan', dotClass: 'bg-cyan-400', ringClass: 'ring-cyan-400/60' },
  { code: 7, name: 'Biały', dotClass: 'bg-white', ringClass: 'ring-white/60' },
  { code: 0, name: 'Zgaś', dotClass: 'bg-base-300 border border-base-content/30', ringClass: 'ring-base-content/40' },
];

async function handleScan(): Promise<void> {
  await bleStore.startScan();
}

async function handleConnect(scanResult: ScanResult): Promise<void> {
  connectingDeviceId.value = scanResult.device.deviceId;
  try {
    await bleStore.connectToDevice({
      deviceId: scanResult.device.deviceId,
      name: scanResult.localName || scanResult.device.name || 'PodTrainer',
    });
  } catch {
    // Błąd prezentowany przez bleStore.lastError
  } finally {
    connectingDeviceId.value = null;
  }
}

async function handlePing(): Promise<void> {
  isPinging.value = true;
  pingSuccess.value = false;
  bleStore.clearError();

  const mask = (1 << bleStore.configuredPodCount) - 1;
  try {
    await bleStore.sendPing(mask);
    pingSuccess.value = true;
    setTimeout(() => {
      pingSuccess.value = false;
    }, 2000);
  } catch (e: unknown) {
    const msg = e instanceof Error ? e.message : String(e);
    bleStore.lastError = `Nie udało się wysłać komendy Ping: ${msg}`;
  } finally {
    isPinging.value = false;
  }
}

async function handleColorTest(colorCode: number): Promise<void> {
  isSendingColor.value = true;
  bleStore.clearError();
  try {
    await bleStore.sendColorTest(selectedTestPod.value, colorCode, 0);
    activeTestColor.value = colorCode === 0 ? null : colorCode;
  } catch (e: unknown) {
    const msg = e instanceof Error ? e.message : String(e);
    bleStore.lastError = `Błąd testu koloru: ${msg}`;
  } finally {
    isSendingColor.value = false;
  }
}

async function handleTurnOffAll(): Promise<void> {
  isSendingColor.value = true;
  bleStore.clearError();
  try {
    await bleStore.sendColorTest(0, 0, 0);
    activeTestColor.value = null;
  } catch (e: unknown) {
    const msg = e instanceof Error ? e.message : String(e);
    bleStore.lastError = `Błąd gaszenia podów: ${msg}`;
  } finally {
    isSendingColor.value = false;
  }
}

async function handleDisconnect(): Promise<void> {
  activeTestColor.value = null;
  await bleStore.disconnect();
}

function formatDeviceId(id: string): string {
  return id.length > 20 ? `${id.substring(0, 17)}...` : id;
}

function podButtonLabel(id: number): string {
  if (id === 0) return '0 • Wszystkie';
  if (id === 1) return '1 • Master';
  return String(id);
}
</script>

<template>
  <div class="p-4 flex flex-col gap-5 max-w-lg mx-auto">
    <div class="animate-fade-in-up">
      <h2 class="text-2xl font-extrabold tracking-tight">Połączenie</h2>
      <p class="text-sm opacity-50 mt-1">Skonfiguruj sieć BLE i przetestuj aktywne pody</p>
    </div>

    <div v-if="bleStore.lastError" role="alert" class="alert alert-error shadow-md">
      <span class="text-sm flex-1">{{ bleStore.lastError }}</span>
      <button class="btn btn-ghost btn-xs" @click="bleStore.clearError()">✕</button>
    </div>

    <template v-if="bleStore.isConnected">
      <!-- Karta połączenia i Ping -->
      <div class="card bg-base-200 shadow-xl animate-scale-in">
        <div class="card-body gap-5">
          <div class="flex items-center justify-between">
            <div class="badge badge-success gap-2 py-3 px-4 font-semibold">
              <SignalIcon class="h-4 w-4" />
              Połączono: {{ bleStore.deviceName }}
            </div>
            <button
              id="btn-disconnect"
              class="btn btn-ghost btn-sm text-error"
              title="Rozłącz"
              @click="handleDisconnect"
            >
              <XMarkIcon class="h-5 w-5" />
            </button>
          </div>

          <div class="divider my-0"></div>

          <div>
            <label class="label">
              <span class="text-sm font-medium">Liczba posiadanych podów</span>
              <span class="text-sm font-bold text-primary">{{ bleStore.configuredPodCount }}</span>
            </label>
            <input
              id="range-pod-count"
              type="range"
              :min="2"
              :max="16"
              :step="1"
              v-model.number="bleStore.configuredPodCount"
              class="range range-primary range-sm"
            />
            <div class="flex justify-between text-[10px] text-base-content/40 px-1 mt-1">
              <span>2</span>
              <span>6</span>
              <span>10</span>
              <span>13</span>
              <span>16</span>
            </div>
            <p class="text-xs opacity-50 mt-2">
              Wartość zapisuje się automatycznie jako domyślna dla wszystkich gier.
            </p>
          </div>

          <button
            id="btn-ping"
            class="btn btn-accent w-full"
            :disabled="isPinging"
            @click="handlePing"
          >
            <span v-if="isPinging" class="loading loading-spinner loading-sm"></span>
            <CheckCircleIcon v-else-if="pingSuccess" class="h-5 w-5" />
            <SignalIcon v-else class="h-5 w-5" />
            {{ pingSuccess ? 'Wysłano Ping!' : 'Testuj Pody (Ping)' }}
          </button>
        </div>
      </div>

      <!-- Karta testu kolorów LED (Pod 0–10) -->
      <div class="card bg-base-200 shadow-xl animate-fade-in-up delay-100">
        <div class="card-body gap-4">
          <div class="flex items-center justify-between">
            <div class="flex items-center gap-2">
              <SwatchIcon class="h-5 w-5 text-primary" />
              <h3 class="font-bold text-base">Test kolorów LED</h3>
            </div>
            <button
              class="btn btn-ghost btn-xs text-error"
              :disabled="isSendingColor"
              @click="handleTurnOffAll"
            >
              Zgaś wszystkie
            </button>
          </div>

          <!-- Wybór poda: 0..10 -->
          <div>
            <div class="text-xs font-medium opacity-60 mb-2">
              Wybierz pod (0 = wszystkie, 1 = Master, 2–10 = Slave):
            </div>
            <div class="flex flex-wrap gap-1.5">
              <button
                v-for="id in testPodIds"
                :key="id"
                type="button"
                class="btn btn-xs font-bold"
                :class="selectedTestPod === id
                  ? 'btn-primary'
                  : 'btn-outline border-base-300'"
                @click="selectedTestPod = id"
              >
                {{ podButtonLabel(id) }}
              </button>
            </div>
          </div>

          <!-- Wybór koloru -->
          <div>
            <div class="text-xs font-medium opacity-60 mb-2">
              Kliknij kolor, aby zapalić {{ selectedTestPod === 0 ? 'wszystkie pody' : `Pod #${selectedTestPod}` }}:
            </div>
            <div class="grid grid-cols-2 sm:grid-cols-4 gap-2">
              <button
                v-for="c in TEST_COLORS"
                :key="c.code"
                type="button"
                class="btn btn-sm justify-start gap-2 bg-base-300/70 hover:bg-base-300 border-0"
                :class="activeTestColor === c.code ? `ring-2 ${c.ringClass}` : ''"
                :disabled="isSendingColor"
                @click="handleColorTest(c.code)"
              >
                <span class="w-3.5 h-3.5 rounded-full shrink-0" :class="c.dotClass"></span>
                <span class="text-xs font-semibold truncate">{{ c.name }}</span>
              </button>
            </div>
          </div>

          <p class="text-[11px] opacity-40">
            Pod świeci do czasu zmiany koloru, kliknięcia „Zgaś” lub wciśnięcia fizycznego przycisku na podzie.
          </p>
        </div>
      </div>
    </template>

    <template v-else>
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

      <p
        v-if="!bleStore.isScanning && bleStore.scanResults.length === 0"
        class="text-center text-sm opacity-40 animate-fade-in-up delay-100"
      >
        Naciśnij przycisk, aby wyszukać urządzenie Master PodTrainer w pobliżu
      </p>

      <div class="flex flex-col gap-3">
        <div
          v-for="(result, index) in bleStore.scanResults"
          :key="result.device.deviceId"
          class="card bg-base-200 shadow-lg animate-scale-in"
          :style="{ animationDelay: `${index * 80}ms` }"
        >
          <div class="card-body p-4">
            <div class="flex items-center justify-between gap-3">
              <div class="min-w-0">
                <div class="font-bold text-base truncate">
                  {{ result.localName || result.device.name || 'PodTrainer' }}
                </div>
                <div class="text-xs opacity-40 font-mono mt-0.5 truncate">
                  {{ formatDeviceId(result.device.deviceId) }}
                </div>
                <div v-if="result.rssi !== undefined" class="text-xs mt-1">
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
                class="btn btn-primary btn-sm shrink-0"
                :disabled="connectingDeviceId !== null"
                @click="handleConnect(result)"
              >
                <span
                  v-if="connectingDeviceId === result.device.deviceId"
                  class="loading loading-spinner loading-xs"
                ></span>
                <span v-else>Połącz</span>
              </button>
            </div>
          </div>
        </div>
      </div>
    </template>
  </div>
</template>
