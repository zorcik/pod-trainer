<script setup lang="ts">
import { computed, onMounted } from 'vue';
import { useRouter } from 'vue-router';
import { useGameStore, MODE_SEQUENCE } from '../stores/useGameStore';
import { useBleStore } from '../stores/useBleStore';

const router = useRouter();
const gameStore = useGameStore();
const bleStore = useBleStore();

const winnerLabel = computed(() => {
  if (!gameStore.isMultiplayer) return '';
  const ranked = gameStore.rankedPlayers;
  if (ranked.length < 2) return 'Trening Zakończony!';
  if (ranked[0].score === ranked[1].score) return 'Remis!';
  return `Wygrywa Gracz ${ranked[0].playerId} (${ranked[0].color.name})!`;
});

function medalForRank(rank: number): string {
  if (rank === 1) return '🥇';
  if (rank === 2) return '🥈';
  if (rank === 3) return '🥉';
  return `${rank}.`;
}

onMounted(() => {
  if (!gameStore.hasFinishedGame && gameStore.hits === 0 && gameStore.misses === 0) {
    router.replace('/');
  }
});

async function handleReplay(): Promise<void> {
  try {
    await gameStore.replayGame();
    router.push('/play');
  } catch (e) {
    console.error('Błąd powtórki:', e);
    router.push('/');
  }
}

function handleBackToMenu(): void {
  gameStore.resetGameState();
  router.push('/');
}
</script>

<template>
  <div class="flex flex-col items-center p-6 min-h-screen bg-base-100 pt-safe pb-safe">
    <div class="text-center mt-6 animate-fade-in-up">
      <div class="text-5xl mb-3">🏆</div>
      <h1 class="text-2xl sm:text-3xl font-black text-primary tracking-tight">
        {{ gameStore.isMultiplayer ? winnerLabel : 'Trening Zakończony!' }}
      </h1>
      <p class="text-sm opacity-50 mt-2">{{ gameStore.gameModeName }}</p>
    </div>

    <div
      v-if="gameStore.endedByDisconnect"
      role="alert"
      class="alert alert-warning w-full max-w-sm mt-5 text-sm"
    >
      Gra została przerwana z powodu utraty połączenia Bluetooth.
    </div>

    <!-- Ranking Multiplayer (2 do 6 graczy) -->
    <div
      v-if="gameStore.isMultiplayer"
      class="flex flex-col gap-2.5 w-full max-w-sm mt-6 animate-fade-in-up delay-100"
    >
      <div
        v-for="p in gameStore.rankedPlayers"
        :key="p.playerId"
        class="flex items-center justify-between rounded-2xl bg-base-200 px-4 py-3 shadow-lg border-l-4"
        :class="p.color.borderClass"
      >
        <div class="flex items-center gap-3">
          <span class="text-xl font-black w-7 text-center">{{ medalForRank(p.rank) }}</span>
          <div>
            <div class="flex items-center gap-1.5">
              <span class="w-2.5 h-2.5 rounded-full" :class="p.color.dotClass"></span>
              <span class="font-bold text-sm" :class="p.color.textClass">
                Gracz {{ p.playerId }} ({{ p.color.name }})
              </span>
            </div>
            <div class="text-xs opacity-50 mt-0.5">
              śr. reakcja: {{ p.avgReaction > 0 ? `${p.avgReaction} ms` : '—' }}
            </div>
          </div>
        </div>
        <div class="text-right">
          <div class="text-3xl font-black text-white tabular-nums">{{ p.score }}</div>
          <div class="text-[10px] uppercase opacity-40">trafień</div>
        </div>
      </div>
    </div>

    <!-- Karty statystyk ogólnych -->
    <div class="stats stats-vertical shadow-xl w-full max-w-sm mt-6 animate-fade-in-up delay-100">
      <div v-if="!gameStore.isMultiplayer" class="stat bg-base-200">
        <div class="stat-title text-xs uppercase tracking-wider opacity-60">
          {{ gameStore.gameMode === MODE_SEQUENCE ? 'Ukończone rundy' : 'Zdobyte Punkty' }}
        </div>
        <div class="stat-value text-primary tabular-nums">{{ gameStore.score }}</div>
        <div class="stat-desc mt-1">
          {{ gameStore.hits }} trafień • {{ gameStore.misses }} pudeł
          <span v-if="gameStore.isDecoyMode"> • {{ gameStore.fouls }} pułapek</span>
        </div>
      </div>

      <div class="stat bg-base-200">
        <div class="stat-title text-xs uppercase tracking-wider opacity-60">Skuteczność</div>
        <div class="stat-value text-accent tabular-nums">{{ gameStore.hitRatio }}%</div>
        <div class="stat-desc mt-1">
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

      <div class="stat bg-base-200">
        <div class="stat-title text-xs uppercase tracking-wider opacity-60">Średni czas reakcji</div>
        <div class="stat-value tabular-nums">
          <span class="text-info">{{ gameStore.averageReaction }}</span>
          <span class="text-lg opacity-50 ml-1">ms</span>
        </div>
      </div>

      <div class="stat bg-base-200">
        <div class="stat-title text-xs uppercase tracking-wider opacity-60">Najszybszy cios</div>
        <div class="stat-value tabular-nums">
          <span class="text-success">{{ gameStore.bestReaction }}</span>
          <span class="text-lg opacity-50 ml-1">ms</span>
        </div>
      </div>

      <div class="stat bg-base-200">
        <div class="stat-title text-xs uppercase tracking-wider opacity-60">Najwolniejszy cios</div>
        <div class="stat-value tabular-nums">
          <span class="text-warning">{{ gameStore.worstReaction }}</span>
          <span class="text-lg opacity-50 ml-1">ms</span>
        </div>
      </div>
    </div>

    <!-- Mini wykres ostatnich reakcji -->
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

    <!-- Akcje -->
    <div class="flex flex-col w-full max-w-sm gap-3 mt-8 animate-fade-in-up delay-400">
      <button
        id="btn-replay"
        class="btn btn-primary btn-wide btn-lg w-full shadow-lg shadow-primary/20 font-bold"
        :disabled="!bleStore.isConnected"
        @click="handleReplay"
      >
        🔄 Graj Ponownie
      </button>

      <button
        id="btn-back-menu"
        class="btn btn-outline btn-wide w-full"
        @click="handleBackToMenu"
      >
        Wróć do Menu
      </button>
    </div>

    <div class="h-8"></div>
  </div>
</template>
