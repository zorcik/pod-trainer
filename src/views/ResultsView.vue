<script setup>
/**
 * ResultsView.vue — Ekran podsumowania po zakończeniu gry
 *
 * Cel (doc 06, sekcja 2.4):
 *   - Automatyczne przekierowanie po sygnale Game Over (0x20)
 *   - Rozbudowana analiza wyników z useGameStore
 *   - Statystyki: punkty, skuteczność, średni/najszybszy czas reakcji
 *   - Przyciski: "Graj Ponownie" i "Wróć do Menu"
 *
 * Dane z useGameStore (zachowane po endGame — nie są resetowane):
 *   - score, hits, misses → finalne wyniki
 *   - reactionTimes[] → pełna historia trafień
 *   - hitRatio, averageReaction, bestReaction → computed gettery
 *   - gameModeName → nazwa trybu do wyświetlenia
 *   - lastGameConfig → do "Graj Ponownie" (replayGame)
 */
import { onMounted } from 'vue';
import { useRouter } from 'vue-router';
import { useGameStore } from '../stores/useGameStore.js';
import { useBleStore } from '../stores/useBleStore.js';

const router = useRouter();
const gameStore = useGameStore();
const bleStore = useBleStore();

/**
 * Zabezpieczenie: jeśli użytkownik wejdzie na /results bez danych
 * (np. wpisując URL), przekieruj go na dashboard.
 */
onMounted(() => {
  if (gameStore.hits === 0 && gameStore.misses === 0 && gameStore.score === 0) {
    router.replace('/');
  }
});

/**
 * Powtórz grę z identyczną konfiguracją (doc 06: "Graj Ponownie").
 * Używa lastGameConfig zapisanego w store.
 */
async function handleReplay() {
  try {
    await gameStore.replayGame();
    router.push('/play');
  } catch (e) {
    console.error('Błąd powtórki:', e);
    router.push('/');
  }
}

/** Wróć do menu głównego (Dashboard) */
function handleBackToMenu() {
  gameStore.resetGameState();
  router.push('/');
}
</script>

<template>
  <div class="flex flex-col items-center p-6 min-h-screen bg-base-100 pt-safe pb-safe">

    <!-- ═══ Nagłówek z animacją wjazdu (doc 06: animate-fade-in-up) ═══ -->
    <div class="text-center mt-8 animate-fade-in-up">
      <div class="text-5xl mb-3">🏆</div>
      <h1 class="text-3xl font-black text-primary tracking-tight">
        Trening Zakończony!
      </h1>
      <p class="text-sm opacity-50 mt-2">{{ gameStore.gameModeName }}</p>
    </div>

    <!-- ═══════════════════════════════════════════ -->
    <!-- KARTY STATYSTYK (doc 06, sekcja 2.4)       -->
    <!--                                             -->
    <!-- DaisyUI stats w układzie pionowym           -->
    <!-- Każdy stat pobiera dane z useGameStore      -->
    <!-- ═══════════════════════════════════════════ -->
    <div class="stats stats-vertical shadow-xl w-full max-w-sm mt-8 animate-fade-in-up delay-100">

      <!-- Zdobyte Punkty (doc 06: stat-value text-primary) -->
      <div class="stat bg-base-200">
        <div class="stat-title text-xs uppercase tracking-wider opacity-60">Zdobyte Punkty</div>
        <!-- score: finalna wartość z useGameStore -->
        <div class="stat-value text-primary tabular-nums">{{ gameStore.score }}</div>
        <div class="stat-desc mt-1">
          {{ gameStore.hits }} trafień • {{ gameStore.misses }} pudeł
        </div>
      </div>

      <!-- Skuteczność (doc 06: Hit Ratio) -->
      <div class="stat bg-base-200">
        <div class="stat-title text-xs uppercase tracking-wider opacity-60">Skuteczność</div>
        <!-- hitRatio: computed getter = hits / (hits + misses) * 100 -->
        <div class="stat-value text-accent tabular-nums">{{ gameStore.hitRatio }}%</div>
        <div class="stat-desc mt-1">
          <!-- Pasek postępu wizualizujący skuteczność -->
          <progress
            class="progress w-full"
            :class="gameStore.hitRatio >= 80 ? 'progress-success'
                  : gameStore.hitRatio >= 50 ? 'progress-warning'
                  : 'progress-error'"
            :value="gameStore.hitRatio"
            max="100"
          ></progress>
        </div>
      </div>

      <!-- Średni Czas Reakcji (doc 06: stat-value text-accent) -->
      <div class="stat bg-base-200">
        <div class="stat-title text-xs uppercase tracking-wider opacity-60">Średni czas reakcji</div>
        <!-- averageReaction: computed getter = mean(reactionTimes[].time) -->
        <div class="stat-value tabular-nums">
          <span class="text-info">{{ gameStore.averageReaction }}</span>
          <span class="text-lg opacity-50 ml-1">ms</span>
        </div>
      </div>

      <!-- Najszybszy Cios (doc 06: stat-value text-success) -->
      <div class="stat bg-base-200">
        <div class="stat-title text-xs uppercase tracking-wider opacity-60">Najszybszy cios</div>
        <!-- bestReaction: computed getter = min(reactionTimes[].time) -->
        <div class="stat-value tabular-nums">
          <span class="text-success">{{ gameStore.bestReaction }}</span>
          <span class="text-lg opacity-50 ml-1">ms</span>
        </div>
      </div>

      <!-- Najwolniejszy Cios -->
      <div class="stat bg-base-200">
        <div class="stat-title text-xs uppercase tracking-wider opacity-60">Najwolniejszy cios</div>
        <!-- worstReaction: computed getter = max(reactionTimes[].time) -->
        <div class="stat-value tabular-nums">
          <span class="text-warning">{{ gameStore.worstReaction }}</span>
          <span class="text-lg opacity-50 ml-1">ms</span>
        </div>
      </div>
    </div>

    <!-- ═══ Ostatnie czasy reakcji (mini wykres) ═══ -->
    <div
      v-if="gameStore.reactionTimes.length > 0"
      class="w-full max-w-sm mt-6 animate-fade-in-up delay-300"
    >
      <h3 class="text-xs uppercase tracking-widest opacity-40 mb-3 text-center">Ostatnie reakcje</h3>
      <div class="flex items-end justify-center gap-1 h-16">
        <div
          v-for="(rt, i) in gameStore.reactionTimes.slice(-20)"
          :key="i"
          class="flex-1 max-w-3 rounded-t transition-all"
          :class="rt.time < gameStore.averageReaction ? 'bg-success' : 'bg-warning'"
          :style="{ height: `${Math.min(100, Math.max(10, (rt.time / (gameStore.worstReaction || 1)) * 100))}%` }"
          :title="`${rt.time}ms`"
        ></div>
      </div>
    </div>

    <!-- ═══════════════════════════════════════════ -->
    <!-- SEKCJA AKCJI (doc 06, sekcja 2.4)          -->
    <!-- ═══════════════════════════════════════════ -->
    <div class="flex flex-col w-full max-w-sm gap-3 mt-8 animate-fade-in-up delay-400">

      <!-- Graj Ponownie — wysyła ten sam payload (doc 06) -->
      <button
        id="btn-replay"
        class="btn btn-primary btn-wide btn-lg w-full shadow-lg shadow-primary/20 font-bold"
        :disabled="!bleStore.isConnected"
        @click="handleReplay"
      >
        🔄 Graj Ponownie
      </button>

      <!-- Wróć do Menu (doc 06) -->
      <button
        id="btn-back-menu"
        class="btn btn-outline btn-wide w-full"
        @click="handleBackToMenu"
      >
        Wróć do Menu
      </button>
    </div>

    <!-- Spacer dolny -->
    <div class="h-8"></div>
  </div>
</template>
