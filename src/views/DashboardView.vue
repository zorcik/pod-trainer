<script setup>
/**
 * DashboardView.vue — Menu główne: wybór scenariusza gry
 *
 * Cel (doc 06, sekcja 2.2):
 *   - Siatka kart z predefiniowanymi scenariuszami gier
 *   - Kliknięcie karty → modal konfiguracji → przycisk START
 *   - Sprawdzanie połączenia BLE przed startem gry
 *
 * Scenariusze gier pobierane z useGameStore.GAME_PRESETS (doc 05).
 */
import { ref, reactive, nextTick } from 'vue';
import { useRouter } from 'vue-router';
import { useGameStore } from '../stores/useGameStore.js';
import { useBleStore } from '../stores/useBleStore.js';

const router = useRouter();
const gameStore = useGameStore();
const bleStore = useBleStore();

/** Aktualnie wybrany preset gry (do modala konfiguracji) */
const selectedGame = ref(null);

/** Edytowalna kopia konfiguracji (użytkownik może zmieniać parametry) */
const editConfig = reactive({
  mode: 0,
  podCount: 6,
  timeLim: 60,
  scoreLim: 0,
  timeout: 1000,
  delMin: 200,
  delMax: 800,
  colors: 0x01,
  flags: 0x00,
});

/** Referencja do elementu <dialog> */
const configModal = ref(null);

/** Flaga ładowania (wysyłanie schematu BLE) */
const isLaunching = ref(false);

/** Komunikat błędu (np. brak połączenia BLE) */
const errorMsg = ref('');

/**
 * Otwórz modal konfiguracji dla wybranego presetu gry.
 * Kopiuje domyślne parametry presetu do edytowalnego obiektu.
 * @param {Object} preset — Element z GAME_PRESETS
 */
function openConfig(preset) {
  errorMsg.value = '';
  selectedGame.value = preset;

  // Skopiuj konfigurację presetu do edytowalnego obiektu
  Object.assign(editConfig, preset.config);

  nextTick(() => {
    configModal.value?.showModal();
  });
}

/** Zamknij modal konfiguracji */
function closeModal() {
  configModal.value?.close();
}

/**
 * Uruchom grę z bieżącą konfiguracją.
 * 1. Sprawdza połączenie BLE
 * 2. Wywołuje gameStore.startGame()
 * 3. Nawiguje do /play
 */
async function launchGame() {
  // Walidacja: czy BLE jest podłączony?
  if (!bleStore.isConnected) {
    errorMsg.value = 'Najpierw połącz się z PodTrainer w zakładce Połączenie!';
    return;
  }

  isLaunching.value = true;
  errorMsg.value = '';

  try {
    // Startuj grę (buduje schema, wysyła BLE, uruchamia timer)
    await gameStore.startGame(editConfig, selectedGame.value?.name || 'Gra');

    // Zamknij modal i przejdź do ekranu gry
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

    <!-- ═══ Header ═══ -->
    <div class="mb-5 animate-fade-in-up">
      <h2 class="text-2xl font-extrabold tracking-tight">Wybierz Trening</h2>
      <p class="text-sm opacity-50 mt-1">{{ gameStore.GAME_PRESETS.length }} scenariuszy treningowych</p>
    </div>

    <!-- ═══ Grid kart gier (doc 06: grid grid-cols-1 md:grid-cols-2 gap-4) ═══ -->
    <div class="grid grid-cols-1 md:grid-cols-2 gap-4">

      <div
        v-for="(preset, index) in gameStore.GAME_PRESETS"
        :key="preset.id"
        class="card bg-base-200 shadow-xl border border-base-300/50 hover:border-primary/30 transition-all duration-300 cursor-pointer active:scale-[0.98] animate-fade-in-up"
        :style="{ animationDelay: `${index * 80}ms` }"
        @click="openConfig(preset)"
      >
        <div class="card-body p-5">
          <!-- Ikona + badge graczy -->
          <div class="flex items-center justify-between">
            <span class="text-4xl">{{ preset.icon }}</span>
            <div
              class="badge badge-outline font-semibold text-xs"
              :class="preset.players === 1 ? 'badge-info' : 'badge-warning'"
            >
              {{ preset.players === 1 ? '1 Gracz' : '2 Graczy' }}
            </div>
          </div>

          <!-- Nazwa gry -->
          <h3 class="card-title text-lg font-bold mt-2" :class="preset.accent">
            {{ preset.name }}
          </h3>

          <!-- Podtytuł -->
          <p class="text-sm font-medium opacity-60">{{ preset.subtitle }}</p>

          <!-- Opis -->
          <p class="text-xs opacity-40 mt-1 leading-relaxed">{{ preset.description }}</p>

          <!-- Akcja -->
          <div class="card-actions justify-end mt-3">
            <button
              class="btn btn-primary btn-sm"
              @click.stop="openConfig(preset)"
            >
              Graj
            </button>
          </div>
        </div>
      </div>

    </div>

    <!-- ═══════════════════════════════════════════ -->
    <!-- MODAL KONFIGURACJI GRY                     -->
    <!-- ═══════════════════════════════════════════ -->
    <dialog ref="configModal" class="modal modal-bottom sm:modal-middle">
      <div class="modal-box bg-base-200" v-if="selectedGame">

        <!-- Header modala -->
        <div class="flex items-center gap-3 mb-4">
          <span class="text-3xl">{{ selectedGame.icon }}</span>
          <div>
            <h3 class="text-xl font-bold" :class="selectedGame.accent">{{ selectedGame.name }}</h3>
            <p class="text-sm opacity-60">{{ selectedGame.description }}</p>
          </div>
        </div>

        <div class="divider my-2"></div>

        <!-- Komunikat błędu -->
        <div v-if="errorMsg" role="alert" class="alert alert-error mb-4">
          <span class="text-sm">{{ errorMsg }}</span>
        </div>

        <!-- ═══ Suwaki konfiguracji ═══ -->
        <div class="space-y-5">

          <!-- Czas gry (tylko jeśli preset ma limit czasu) -->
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

          <!-- Limit punktów (tylko jeśli preset ma limit) -->
          <div v-if="editConfig.scoreLim > 0">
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
              <span class="text-sm font-medium">Trudność (czas na reakcję)</span>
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
              :min="3"
              :max="16"
              :step="1"
              v-model.number="editConfig.podCount"
              class="range range-info range-sm"
            />
          </div>

        </div>

        <!-- Przyciski akcji -->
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

      <!-- Backdrop (klik poza modal zamyka go) -->
      <form method="dialog" class="modal-backdrop">
        <button @click="closeModal">zamknij</button>
      </form>
    </dialog>
  </div>
</template>
