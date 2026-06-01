<script setup>
/**
 * ActiveGameView.vue — Ekran trwającej gry
 *
 * Cel (doc 06, sekcja 2.3):
 *   - Maksymalne skupienie uwagi użytkownika, brak rozpraszaczy
 *   - Ogromny centralny timer (MM:SS), pulsuje < 10s
 *   - Dynamiczna punktacja (singleplayer / multiplayer)
 *   - Przycisk STOP
 *
 * Widok RYGORYSTYCZNIE podpięty pod useGameStore (doc 06):
 *   - timeLeft / formattedTimeLeft / formattedElapsed → zegar
 *   - score / playerScores → punktacja
 *   - isGameActive → nawigacja do ResultsView po zakończeniu
 *   - hits / misses → licznik zdarzeń
 *   - isMultiplayer → przełączanie layoutu single/multi
 *   - totalGameTime → wykrywanie trybu bez limitu (0)
 */
import { watch, onMounted } from 'vue';
import { useRouter } from 'vue-router';
import { useGameStore } from '../stores/useGameStore.js';

const router = useRouter();
const gameStore = useGameStore();

/**
 * Watcher na isGameActive:
 * Gdy gra się kończy (Game Over 0x20 lub ręczny STOP) →
 * automatyczne przekierowanie na ekran wyników.
 *
 * To jest jedyny mechanizm nawigacji z tego widoku — widok
 * nie decyduje kiedy się zamknąć, reaguje na zmianę stanu w store.
 */
watch(
  () => gameStore.isGameActive,
  (active) => {
    if (!active) {
      router.replace('/results');
    }
  }
);

/**
 * Zabezpieczenie: jeśli użytkownik wejdzie na /play bez aktywnej gry
 * (np. wpisując URL ręcznie), przekieruj go na dashboard.
 */
onMounted(() => {
  if (!gameStore.isGameActive) {
    router.replace('/');
  }
});

/**
 * Obsługa przycisku STOP.
 * Wysyła CMD 0x12 do Mastera i kończy grę (doc 06: payload 0x12).
 */
async function handleStop() {
  await gameStore.stopGame();
  // Nawigacja nastąpi automatycznie przez watcher na isGameActive
}
</script>

<template>
  <!-- Pełnoekranowy layout gry — brak nawigacji (ukryta w App.vue) -->
  <div class="flex flex-col items-center justify-center min-h-screen bg-base-100 px-4 pt-safe pb-safe">

    <!-- ═══ Nazwa trybu gry ═══ -->
    <div class="text-sm font-bold uppercase tracking-widest opacity-40 mb-2 animate-fade-in-up">
      <!-- gameModeName: nazwa trybu z useGameStore, np. "Reflex Strike" -->
      {{ gameStore.gameModeName }}
    </div>

    <!-- ═══════════════════════════════════════════ -->
    <!-- TIMER — główny punkt skupienia (doc 06)    -->
    <!--                                             -->
    <!-- Klasy z doc 06:                             -->
    <!--   text-[8rem] font-black tabular-nums       -->
    <!--   tracking-tighter text-white drop-shadow-md -->
    <!--                                             -->
    <!-- Pulsacja: gdy timeLeft < 10s i istnieje      -->
    <!-- limit czasu (totalGameTime > 0)             -->
    <!-- ═══════════════════════════════════════════ -->
    <div
      class="text-7xl sm:text-[8rem] font-black tabular-nums tracking-tighter drop-shadow-lg transition-colors duration-300 animate-scale-in"
      :class="[
        /* Kolor: normalny biały, < 10s → czerwony pulsujący */
        gameStore.totalGameTime > 0 && gameStore.timeLeft <= 10
          ? 'text-error animate-pulse'
          : 'text-white',
      ]"
    >
      <!-- formattedTimeLeft: odliczanie w dół (np. "01:00") -->
      <!-- formattedElapsed: liczenie w górę (tryb bez limitu) -->
      {{ gameStore.totalGameTime > 0
          ? gameStore.formattedTimeLeft
          : gameStore.formattedElapsed }}
    </div>

    <!-- Etykieta pod timerem -->
    <div class="text-xs uppercase tracking-widest opacity-30 mt-1">
      {{ gameStore.totalGameTime > 0 ? 'pozostało' : 'czas gry' }}
    </div>

    <!-- ═══════════════════════════════════════════ -->
    <!-- PUNKTACJA — SINGLEPLAYER (doc 06)          -->
    <!--                                             -->
    <!-- score: reaktywna zmienna z useGameStore     -->
    <!-- Aktualizowana przez handleNotification()    -->
    <!-- przy każdym HIT (0x21) od Mastera          -->
    <!-- ═══════════════════════════════════════════ -->
    <div v-if="!gameStore.isMultiplayer" class="mt-8 text-center animate-fade-in-up">
      <!-- score: ogólny licznik punktów singleplayer -->
      <div class="text-6xl font-black text-primary tabular-nums">
        {{ gameStore.score }}
      </div>
      <div class="text-sm uppercase tracking-widest opacity-50 mt-1">punkty</div>

      <!-- Trafienia / Pudła — mini statystyki na żywo -->
      <div class="flex justify-center gap-8 mt-4 text-sm">
        <!-- hits: inkrementowany przy EVT_HIT (0x21) -->
        <div class="text-center">
          <span class="text-success font-bold text-lg tabular-nums">{{ gameStore.hits }}</span>
          <div class="text-[10px] uppercase opacity-40">Trafienia</div>
        </div>
        <!-- misses: inkrementowany przy EVT_MISS (0x22) -->
        <div class="text-center">
          <span class="text-error font-bold text-lg tabular-nums">{{ gameStore.misses }}</span>
          <div class="text-[10px] uppercase opacity-40">Pudła</div>
        </div>
      </div>
    </div>

    <!-- ═══════════════════════════════════════════ -->
    <!-- PUNKTACJA — MULTIPLAYER (doc 06)           -->
    <!--                                             -->
    <!-- Komponent stats z DaisyUI podzielony na     -->
    <!-- kolory graczy (doc 06, sekcja 2.3):         -->
    <!--   Gracz 1 → border-red-500                 -->
    <!--   Gracz 2 → border-blue-500                -->
    <!--                                             -->
    <!-- playerScores: obiekt { 1: N, 2: M } z Pinii -->
    <!-- ═══════════════════════════════════════════ -->
    <div v-else class="stats shadow w-full max-w-md mt-8 border-t-4 border-base-300 animate-fade-in-up">
      <!-- playerScores[1]: wynik Gracza 1 -->
      <div class="stat place-items-center border-r-4 border-red-500 bg-base-200">
        <div class="stat-title text-red-500 font-bold uppercase text-xs">Gracz 1</div>
        <div class="stat-value text-5xl text-white tabular-nums">{{ gameStore.playerScores[1] }}</div>
      </div>
      <!-- playerScores[2]: wynik Gracza 2 -->
      <div class="stat place-items-center border-r-4 border-blue-500 bg-base-200">
        <div class="stat-title text-blue-500 font-bold uppercase text-xs">Gracz 2</div>
        <div class="stat-value text-5xl text-white tabular-nums">{{ gameStore.playerScores[2] }}</div>
      </div>
    </div>

    <!-- ═══════════════════════════════════════════ -->
    <!-- PRZYCISK STOP (doc 06)                     -->
    <!--                                             -->
    <!-- Wysyła payload 0x12 do Mastera              -->
    <!-- (natychmiastowe zatrzymanie gry)             -->
    <!--                                             -->
    <!-- Klasy z doc 06:                             -->
    <!--   btn btn-error btn-lg w-full max-w-sm      -->
    <!--   mt-12 rounded-full                        -->
    <!-- ═══════════════════════════════════════════ -->
    <button
      id="btn-stop-game"
      class="btn btn-error btn-lg w-full max-w-sm mt-12 rounded-full text-lg font-bold shadow-lg shadow-error/20 active:scale-95 transition-transform"
      @click="handleStop"
    >
      ⏹ ZATRZYMAJ
    </button>

    <!-- Ostatni czas reakcji (podgląd na żywo) -->
    <div
      v-if="gameStore.reactionTimes.length > 0"
      class="mt-6 text-center opacity-50"
    >
      <span class="text-xs uppercase tracking-wider">Ostatnia reakcja: </span>
      <!-- reactionTimes: tablica z useGameStore, ostatni element -->
      <span class="font-bold text-sm text-accent tabular-nums">
        {{ gameStore.reactionTimes[gameStore.reactionTimes.length - 1].time }} ms
      </span>
    </div>

  </div>
</template>
