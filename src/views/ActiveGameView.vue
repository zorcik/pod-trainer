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
  <div class="flex flex-col items-center justify-center min-h-screen bg-base-100 px-4 py-6 pt-safe pb-safe">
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

    <!-- Punktacja Multiplayer (2 do 6 graczy — dynamiczne kolory i wyniki z Mastera) -->
    <div
      v-else
      class="grid gap-3 w-full max-w-md mt-7 animate-fade-in-up"
      :class="gameStore.playerCount === 2 ? 'grid-cols-2' : gameStore.playerCount === 4 ? 'grid-cols-2' : 'grid-cols-2 sm:grid-cols-3'"
    >
      <div
        v-for="pid in gameStore.activePlayerIds"
        :key="pid"
        class="rounded-2xl bg-base-200 p-3.5 text-center shadow-lg border-t-4"
        :class="gameStore.getPlayerColorMeta(pid).borderClass"
      >
        <div class="flex items-center justify-center gap-1.5">
          <span
            class="w-2.5 h-2.5 rounded-full shrink-0"
            :class="gameStore.getPlayerColorMeta(pid).dotClass"
          ></span>
          <span
            class="font-bold uppercase text-xs truncate"
            :class="gameStore.getPlayerColorMeta(pid).textClass"
          >
            G{{ pid }} • {{ gameStore.getPlayerColorMeta(pid).name }}
          </span>
        </div>
        <div class="text-4xl font-black text-white tabular-nums mt-1">
          {{ gameStore.playerScores[pid] ?? 0 }}
        </div>
      </div>
    </div>

    <!-- Przycisk STOP -->
    <button
      id="btn-stop-game"
      class="btn btn-error btn-lg w-full max-w-sm mt-10 rounded-full text-lg font-bold shadow-lg shadow-error/20 active:scale-95 transition-transform"
      @click="handleStop"
    >
      ⏹ ZATRZYMAJ
    </button>

    <!-- Ostatni czas reakcji -->
    <div
      v-if="gameStore.reactionTimes.length > 0"
      class="mt-5 text-center opacity-50"
    >
      <span class="text-xs uppercase tracking-wider">Ostatnia reakcja: </span>
      <span class="font-bold text-sm text-accent tabular-nums">
        {{ gameStore.reactionTimes[gameStore.reactionTimes.length - 1].time }} ms
      </span>
    </div>
  </div>
</template>
