<script setup lang="ts">
import { ref, reactive, computed, nextTick } from 'vue';
import { useRouter } from 'vue-router';
import {
  useGameStore,
  MODE_SPEED_RAMP,
  type GamePreset,
  type GameConfig,
} from '../stores/useGameStore';
import { useBleStore } from '../stores/useBleStore';

const router = useRouter();
const gameStore = useGameStore();
const bleStore = useBleStore();

const activeFilter = ref<'all' | '1p' | '2p'>('all');
const selectedGame = ref<GamePreset | null>(null);
const configModal = ref<HTMLDialogElement | null>(null);
const isLaunching = ref(false);
const errorMsg = ref('');

const editConfig = reactive<GameConfig>({
  mode: 1,
  podCount: 6,
  timeLim: 60,
  scoreLim: 0,
  timeout: 1000,
  delMin: 200,
  delMax: 700,
  colors: 0x01,
  flags: 0x00,
});

const filteredPresets = computed(() => {
  if (activeFilter.value === '1p') {
    return gameStore.GAME_PRESETS.filter((p) => p.players === 1);
  }
  if (activeFilter.value === '2p') {
    return gameStore.GAME_PRESETS.filter((p) => p.players === 2);
  }
  return gameStore.GAME_PRESETS;
});

function openConfig(preset: GamePreset): void {
  errorMsg.value = '';
  selectedGame.value = preset;

  Object.assign(editConfig, preset.config);
  // Użyj globalnej liczby podów z SetupView, ale nie mniej niż wymagane minimum gry
  editConfig.podCount = Math.max(preset.minPods, bleStore.configuredPodCount);

  nextTick(() => {
    configModal.value?.showModal();
  });
}

function closeModal(): void {
  configModal.value?.close();
}

async function launchGame(): Promise<void> {
  if (!bleStore.isConnected) {
    errorMsg.value = 'Najpierw połącz się z PodTrainer w zakładce Połączenie!';
    return;
  }

  if (selectedGame.value && editConfig.podCount < selectedGame.value.minPods) {
    errorMsg.value = `Ten tryb wymaga minimum ${selectedGame.value.minPods} podów.`;
    return;
  }

  isLaunching.value = true;
  errorMsg.value = '';

  try {
    await gameStore.startGame({ ...editConfig }, selectedGame.value?.name || 'Gra');
    closeModal();
    router.push('/play');
  } catch (e) {
    console.error('Błąd startu gry:', e);
    errorMsg.value = 'Nie udało się uruchomić gry. Sprawdź połączenie BLE.';
  } finally {
    isLaunching.value = false;
  }
}
</script>

<template>
  <div class="p-4 max-w-2xl mx-auto">
    <div class="mb-4 animate-fade-in-up">
      <h2 class="text-2xl font-extrabold tracking-tight">Wybierz Trening</h2>
      <p class="text-sm opacity-50 mt-1">
        {{ gameStore.GAME_PRESETS.length }} scenariuszy • skonfigurowane pody: {{ bleStore.configuredPodCount }}
      </p>
    </div>

    <!-- Filtr trybów -->
    <div class="join w-full mb-5">
      <button
        class="btn btn-sm join-item flex-1"
        :class="activeFilter === 'all' ? 'btn-primary' : 'btn-ghost bg-base-200'"
        @click="activeFilter = 'all'"
      >
        Wszystkie ({{ gameStore.GAME_PRESETS.length }})
      </button>
      <button
        class="btn btn-sm join-item flex-1"
        :class="activeFilter === '1p' ? 'btn-primary' : 'btn-ghost bg-base-200'"
        @click="activeFilter = '1p'"
      >
        1 Gracz
      </button>
      <button
        class="btn btn-sm join-item flex-1"
        :class="activeFilter === '2p' ? 'btn-primary' : 'btn-ghost bg-base-200'"
        @click="activeFilter = '2p'"
      >
        2 Graczy
      </button>
    </div>

    <!-- Siatka kart gier -->
    <div class="grid grid-cols-1 md:grid-cols-2 gap-4">
      <div
        v-for="(preset, index) in filteredPresets"
        :key="preset.id"
        class="card bg-base-200 shadow-xl border border-base-300/50 hover:border-primary/30 transition-all duration-300 cursor-pointer active:scale-[0.98] animate-fade-in-up"
        :style="{ animationDelay: `${index * 60}ms` }"
        @click="openConfig(preset)"
      >
        <div class="card-body p-5">
          <div class="flex items-center justify-between gap-2">
            <span class="text-4xl">{{ preset.icon }}</span>
            <div class="flex items-center gap-1.5">
              <div v-if="preset.badgeText" class="badge badge-primary badge-xs font-bold py-2">
                {{ preset.badgeText }}
              </div>
              <div
                class="badge badge-outline font-semibold text-xs"
                :class="preset.players === 1 ? 'badge-info' : 'badge-warning'"
              >
                {{ preset.players === 1 ? '1 Gracz' : '2 Graczy' }}
              </div>
            </div>
          </div>

          <h3 class="card-title text-lg font-bold mt-2" :class="preset.accent">
            {{ preset.name }}
          </h3>

          <p class="text-sm font-medium opacity-65">{{ preset.subtitle }}</p>
          <p class="text-xs opacity-45 mt-1 leading-relaxed">{{ preset.description }}</p>

          <div class="card-actions items-center justify-between mt-3">
            <span class="text-[11px] opacity-40">min. {{ preset.minPods }} pody</span>
            <button class="btn btn-primary btn-sm" @click.stop="openConfig(preset)">
              Konfiguruj
            </button>
          </div>
        </div>
      </div>
    </div>

    <!-- Modal konfiguracji -->
    <dialog ref="configModal" class="modal modal-bottom sm:modal-middle">
      <div v-if="selectedGame" class="modal-box bg-base-200">
        <div class="flex items-center gap-3 mb-4">
          <span class="text-3xl">{{ selectedGame.icon }}</span>
          <div>
            <h3 class="text-xl font-bold" :class="selectedGame.accent">{{ selectedGame.name }}</h3>
            <p class="text-sm opacity-60">{{ selectedGame.description }}</p>
          </div>
        </div>

        <div class="divider my-2"></div>

        <div v-if="errorMsg" role="alert" class="alert alert-error mb-4">
          <span class="text-sm">{{ errorMsg }}</span>
        </div>

        <div class="space-y-5">
          <!-- Czas gry -->
          <div v-if="editConfig.timeLim > 0">
            <label class="label">
              <span class="text-sm font-medium">Czas gry</span>
              <span class="text-sm font-bold text-primary">{{ editConfig.timeLim }}s</span>
            </label>
            <input
              type="range"
              :min="15"
              :max="300"
              :step="15"
              v-model.number="editConfig.timeLim"
              class="range range-primary range-sm"
            />
            <div class="flex justify-between text-[10px] text-base-content/40 px-1 mt-1">
              <span>15s</span>
              <span>1m</span>
              <span>2m30s</span>
              <span>5m</span>
            </div>
          </div>

          <!-- Liczba żyć (Turbo Przetrwanie) -->
          <div v-if="editConfig.mode === MODE_SPEED_RAMP">
            <label class="label">
              <span class="text-sm font-medium">Liczba żyć</span>
              <span class="text-sm font-bold text-error">{{ editConfig.scoreLim }} ❤️</span>
            </label>
            <input
              type="range"
              :min="1"
              :max="5"
              :step="1"
              v-model.number="editConfig.scoreLim"
              class="range range-error range-sm"
            />
          </div>

          <!-- Limit punktów (Iron Man) -->
          <div v-else-if="editConfig.scoreLim > 0">
            <label class="label">
              <span class="text-sm font-medium">Limit punktów</span>
              <span class="text-sm font-bold text-secondary">{{ editConfig.scoreLim }}</span>
            </label>
            <input
              type="range"
              :min="10"
              :max="200"
              :step="10"
              v-model.number="editConfig.scoreLim"
              class="range range-secondary range-sm"
            />
          </div>

          <!-- Trudność (timeout) -->
          <div v-if="editConfig.timeout > 0">
            <label class="label">
              <span class="text-sm font-medium">
                {{ editConfig.mode === MODE_SPEED_RAMP ? 'Początkowy czas na reakcję' : 'Czas na reakcję (trudność)' }}
              </span>
              <span class="text-sm font-bold text-accent">{{ editConfig.timeout }}ms</span>
            </label>
            <input
              type="range"
              :min="300"
              :max="3000"
              :step="100"
              v-model.number="editConfig.timeout"
              class="range range-accent range-sm"
            />
            <div class="flex justify-between text-[10px] text-base-content/40 px-1 mt-1">
              <span>Trudne</span>
              <span>Łatwe</span>
            </div>
          </div>

          <!-- Liczba podów -->
          <div>
            <label class="label">
              <span class="text-sm font-medium">Liczba podów</span>
              <span class="text-sm font-bold text-info">{{ editConfig.podCount }}</span>
            </label>
            <input
              type="range"
              :min="selectedGame.minPods"
              :max="16"
              :step="1"
              v-model.number="editConfig.podCount"
              class="range range-info range-sm"
            />
          </div>
        </div>

        <div class="modal-action flex gap-2">
          <button class="btn btn-ghost" @click="closeModal">Anuluj</button>
          <button
            id="btn-start-game"
            class="btn btn-primary flex-1"
            :disabled="isLaunching"
            @click="launchGame"
          >
            <span v-if="isLaunching" class="loading loading-spinner loading-sm"></span>
            🚀 START
          </button>
        </div>
      </div>

      <form method="dialog" class="modal-backdrop">
        <button @click="closeModal">zamknij</button>
      </form>
    </dialog>
  </div>
</template>
