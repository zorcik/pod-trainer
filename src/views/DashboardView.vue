<script setup lang="ts">
import { ref, reactive, computed, nextTick } from 'vue';
import { useRouter } from 'vue-router';
import {
  useGameStore,
  MODE_SPEED_RAMP,
  MODE_COLOR_PARTY,
  PARTY_COLOR_CODES,
  getColorMeta,
  type GamePreset,
  type GameConfig,
} from '../stores/useGameStore';
import { useBleStore } from '../stores/useBleStore';

const router = useRouter();
const gameStore = useGameStore();
const bleStore = useBleStore();

const activeFilter = ref<'all' | '1p' | 'mp'>('all');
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

const isColorParty = computed(() => editConfig.mode === MODE_COLOR_PARTY);

const effectiveMinPods = computed(() => {
  if (!selectedGame.value) return 2;
  if (isColorParty.value) {
    return Math.max(2, Math.min(6, editConfig.colors));
  }
  return selectedGame.value.minPods;
});

const partyPlayerPreview = computed(() => {
  const count = Math.max(2, Math.min(6, editConfig.colors));
  return Array.from({ length: count }, (_, idx) => ({
    playerId: idx + 1,
    color: getColorMeta(PARTY_COLOR_CODES[idx]),
  }));
});

const filteredPresets = computed(() => {
  if (activeFilter.value === '1p') {
    return gameStore.GAME_PRESETS.filter((p) => p.maxPlayers === 1);
  }
  if (activeFilter.value === 'mp') {
    return gameStore.GAME_PRESETS.filter((p) => p.maxPlayers > 1);
  }
  return gameStore.GAME_PRESETS;
});

function formatPlayersBadge(preset: GamePreset): string {
  if (preset.maxPlayers === 1) return '1 Gracz';
  if (preset.minPlayers === preset.maxPlayers) return `${preset.maxPlayers} Graczy`;
  return `${preset.minPlayers}–${preset.maxPlayers} Graczy`;
}

function selectPartyPlayers(count: number): void {
  editConfig.colors = count;
  if (editConfig.podCount < count) {
    editConfig.podCount = count;
  }
}

function openConfig(preset: GamePreset): void {
  errorMsg.value = '';
  selectedGame.value = preset;

  Object.assign(editConfig, preset.config);
  if (preset.config.mode === MODE_COLOR_PARTY) {
    // Domyślna liczba graczy nie przekracza posiadanych podów (min. 2, max. 6)
    const defaultPlayers = Math.max(2, Math.min(6, bleStore.configuredPodCount, preset.config.colors));
    editConfig.colors = defaultPlayers;
    editConfig.podCount = Math.max(defaultPlayers, bleStore.configuredPodCount);
  } else {
    editConfig.podCount = Math.max(preset.minPods, bleStore.configuredPodCount);
  }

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

  if (editConfig.podCount < effectiveMinPods.value) {
    errorMsg.value = `Ten tryb wymaga minimum ${effectiveMinPods.value} podów.`;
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
        :class="activeFilter === 'mp' ? 'btn-primary' : 'btn-ghost bg-base-200'"
        @click="activeFilter = 'mp'"
      >
        Wielu graczy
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
                :class="preset.maxPlayers === 1 ? 'badge-info' : 'badge-warning'"
              >
                {{ formatPlayersBadge(preset) }}
              </div>
            </div>
          </div>

          <h3 class="card-title text-lg font-bold mt-2" :class="preset.accent">
            {{ preset.name }}
          </h3>

          <p class="text-sm font-medium opacity-65">{{ preset.subtitle }}</p>
          <p class="text-xs opacity-45 mt-1 leading-relaxed">{{ preset.description }}</p>

          <div class="card-actions items-center justify-between mt-3">
            <span class="text-[11px] opacity-40">
              {{ preset.config.mode === MODE_COLOR_PARTY ? 'min. = liczba graczy' : `min. ${preset.minPods} pody` }}
            </span>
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
          <!-- KROK 1 dla Wyścigu Kolorów: Wybór liczby graczy (2–6) i podgląd kolorów -->
          <div v-if="isColorParty">
            <label class="label">
              <span class="text-sm font-medium">Liczba graczy</span>
              <span class="text-sm font-bold text-emerald-400">{{ editConfig.colors }} graczy</span>
            </label>
            <div class="grid grid-cols-5 gap-2">
              <button
                v-for="n in [2, 3, 4, 5, 6]"
                :key="n"
                type="button"
                class="btn btn-sm font-bold"
                :class="editConfig.colors === n ? 'btn-primary' : 'btn-outline border-base-300'"
                @click="selectPartyPlayers(n)"
              >
                {{ n }}
              </button>
            </div>
            <!-- Podgląd przypisanych kolorów graczy -->
            <div class="flex flex-wrap gap-1.5 mt-3">
              <div
                v-for="p in partyPlayerPreview"
                :key="p.playerId"
                class="badge badge-sm gap-1.5 py-2.5 px-2.5 bg-base-300 border-0"
              >
                <span class="w-2.5 h-2.5 rounded-full" :class="p.color.dotClass"></span>
                <span class="text-[11px] font-semibold">G{{ p.playerId }}: {{ p.color.name }}</span>
              </div>
            </div>
          </div>

          <!-- Liczba podów -->
          <div>
            <label class="label">
              <span class="text-sm font-medium">Liczba podów</span>
              <span class="text-sm font-bold text-info">
                {{ editConfig.podCount }} (min. {{ effectiveMinPods }})
              </span>
            </label>
            <input
              type="range"
              :min="effectiveMinPods"
              :max="16"
              :step="1"
              v-model.number="editConfig.podCount"
              class="range range-info range-sm"
            />
          </div>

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

          <!-- Czas wyświetlania koloru (sekundy dla Color Party, ms dla pozostałych) -->
          <div v-if="editConfig.timeout > 0">
            <label class="label">
              <span class="text-sm font-medium">
                {{
                  isColorParty
                    ? 'Czas wyświetlania koloru'
                    : editConfig.mode === MODE_SPEED_RAMP
                      ? 'Początkowy czas na reakcję'
                      : 'Czas na reakcję (trudność)'
                }}
              </span>
              <span class="text-sm font-bold text-accent">
                {{ isColorParty ? `${(editConfig.timeout / 1000).toFixed(1)} s` : `${editConfig.timeout}ms` }}
              </span>
            </label>
            <input
              type="range"
              :min="isColorParty ? 1000 : 300"
              :max="isColorParty ? 5000 : 3000"
              :step="isColorParty ? 500 : 100"
              v-model.number="editConfig.timeout"
              class="range range-accent range-sm"
            />
            <div class="flex justify-between text-[10px] text-base-content/40 px-1 mt-1">
              <span>{{ isColorParty ? '1.0 s' : 'Trudne' }}</span>
              <span>{{ isColorParty ? '5.0 s' : 'Łatwe' }}</span>
            </div>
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
