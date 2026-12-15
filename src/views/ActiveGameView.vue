<script setup lang="ts">
import { watch, onMounted } from 'vue';
import { useRouter } from 'vue-router';
import {
  useGameStore,
  MODE_SEQUENCE,
  MODE_SPEED_RAMP,
} from '../stores/useGameStore';

const router = useRouter();
const gameStore = useGameStore();

watch(
  () => gameStore.isGameActive,
  (active) => {
    if (!active) {
      router.replace('/results');
    }
  }
);

onMounted(() => {
  if (!gameStore.isGameActive) {
    router.replace('/');
  }
});

async function handleStop(): Promise<void> {
  await gameStore.stopGame();
}
</script>

<template>
  <div class="flex flex-col items-center justify-center min-h-screen bg-base-100 px-4 pt-safe pb-safe">
    <!-- Nazwa trybu -->
    <div class="text-sm font-bold uppercase tracking-widest opacity-40 mb-2 animate-fade-in-up">
      {{ gameStore.gameModeName }}
    </div>

    <!-- Życia dla trybu Turbo Przetrwanie -->
    <div
      v-if="gameStore.gameMode === MODE_SPEED_RAMP"
      class="flex items-center gap-2 mb-3 text-2xl"
    >
      <span
        v-for="i in gameStore.maxLives"
        :key="i"
        class="transition-all duration-300"
        :class="i <= gameStore.livesLeft ? 'scale-100 opacity-100' : 'scale-75 opacity-20 grayscale'"
      >
        ❤️
      </span>
    </div>

    <!-- Zegar główny -->
    <div
      class="text-7xl sm:text-[8rem] font-black tabular-nums tracking-tighter drop-shadow-lg transition-colors duration-300 animate-scale-in"
      :class="gameStore.totalGameTime > 0 && gameStore.timeLeft <= 10
        ? 'text-error animate-pulse'
        : 'text-white'"
    >
      {{ gameStore.totalGameTime > 0
        ? gameStore.formattedTimeLeft
        : gameStore.formattedElapsed }}
    </div>

    <div class="text-xs uppercase tracking-widest opacity-30 mt-1">
      {{ gameStore.totalGameTime > 0 ? 'pozostało' : 'czas gry' }}
    </div>

    <!-- Punktacja Singleplayer -->
    <div v-if="!gameStore.isMultiplayer" class="mt-8 text-center animate-fade-in-up">
      <div class="text-6xl font-black text-primary tabular-nums">
        {{ gameStore.score }}
      </div>
      <div class="text-sm uppercase tracking-widest opacity-50 mt-1">
        {{ gameStore.gameMode === MODE_SEQUENCE ? 'ukończone rundy' : 'punkty' }}
      </div>

      <div class="flex justify-center gap-8 mt-4 text-sm">
        <div class="text-center">
          <span class="text-success font-bold text-lg tabular-nums">{{ gameStore.hits }}</span>
          <div class="text-[10px] uppercase opacity-40">Trafienia</div>
        </div>
        <div class="text-center">
          <span class="text-error font-bold text-lg tabular-nums">{{ gameStore.misses }}</span>
          <div class="text-[10px] uppercase opacity-40">
            {{ gameStore.isDecoyMode ? 'Błędy' : 'Pudła' }}
          </div>
        </div>
        <div v-if="gameStore.isDecoyMode" class="text-center">
          <span class="text-warning font-bold text-lg tabular-nums">{{ gameStore.fouls }}</span>
          <div class="text-[10px] uppercase opacity-40">Pułapki</div>
        </div>
      </div>
    </div>

    <!-- Punktacja Multiplayer (dynamiczne kolory graczy + wyniki na żywo z Mastera) -->
    <div v-else class="stats shadow w-full max-w-md mt-8 border-t-4 border-base-300 animate-fade-in-up">
      <div
        class="stat place-items-center border-r-4 bg-base-200"
        :class="gameStore.player1Color.borderClass"
      >
        <div class="stat-title font-bold uppercase text-xs" :class="gameStore.player1Color.textClass">
          Gracz 1 ({{ gameStore.player1Color.name }})
        </div>
        <div class="stat-value text-5xl text-white tabular-nums">
          {{ gameStore.playerScores[1] }}
        </div>
      </div>

      <div
        class="stat place-items-center border-r-4 bg-base-200"
        :class="gameStore.player2Color.borderClass"
      >
        <div class="stat-title font-bold uppercase text-xs" :class="gameStore.player2Color.textClass">
          Gracz 2 ({{ gameStore.player2Color.name }})
        </div>
        <div class="stat-value text-5xl text-white tabular-nums">
          {{ gameStore.playerScores[2] }}
        </div>
      </div>
    </div>

    <!-- Przycisk STOP -->
    <button
      id="btn-stop-game"
      class="btn btn-error btn-lg w-full max-w-sm mt-12 rounded-full text-lg font-bold shadow-lg shadow-error/20 active:scale-95 transition-transform"
      @click="handleStop"
    >
      ⏹ ZATRZYMAJ
    </button>

    <!-- Ostatni czas reakcji -->
    <div
      v-if="gameStore.reactionTimes.length > 0"
      class="mt-6 text-center opacity-50"
    >
      <span class="text-xs uppercase tracking-wider">Ostatnia reakcja: </span>
      <span class="font-bold text-sm text-accent tabular-nums">
        {{ gameStore.reactionTimes[gameStore.reactionTimes.length - 1].time }} ms
      </span>
    </div>
  </div>
</template>
