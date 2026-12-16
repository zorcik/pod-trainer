/**
 * useGameStore.ts — Pinia Store: Logika gier PodTrainer (Protokół v2.0)
 *
 * Zgodny z firmware pod_master.ino v2.0:
 *   - 6 trybów silnika (Random/Decoy, Sequence, HomeBase, DuelZones, SpeedRamp, ColorParty 2-6P)
 *   - 9 grywalnych scenariuszy
 *   - 9-bajtowe notyfikacje BLE z autorytatywnymi wynikami Mastera
 */

import { defineStore } from 'pinia';
import { ref, computed } from 'vue';
import { Haptics, ImpactStyle } from '@capacitor/haptics';
import { useBleStore } from './useBleStore';

// ═══ Stałe protokołu v2.0 (zgodne z pod_master.ino) ═══
export const MODE_RANDOM = 1;
export const MODE_SEQUENCE = 2;
export const MODE_HOME_BASE = 3;
export const MODE_DUEL_ZONES = 4;
export const MODE_SPEED_RAMP = 5;
export const MODE_COLOR_PARTY = 6;

export const FLAG_MISS_PENALTY = 0x01;
export const FLAG_MULTI_LIGHT = 0x04;
export const FLAG_NO_REPEAT = 0x08;
export const FLAG_DECOY = 0x10;
export const FLAG_MULTIPLAYER = 0x20;

export const BLE_GAME_OVER = 0x20;
export const BLE_HIT = 0x21;
export const BLE_MISS = 0x22;
export const BLE_ROUND_OK = 0x23;
export const BLE_FOUL = 0x24;

/** Paleta 6 graczy — dokładnie ta sama kolejność co PARTY_COLORS w pod_master.ino */
export const PARTY_COLOR_CODES = [1, 2, 4, 3, 5, 6] as const;

export interface GameConfig {
  mode: number;
  podCount: number;
  timeLim: number;
  scoreLim: number;
  timeout: number;
  delMin: number;
  delMax: number;
  colors: number;
  flags: number;
}

export interface GamePreset {
  id: string;
  name: string;
  subtitle: string;
  description: string;
  icon: string;
  minPlayers: number;
  maxPlayers: number;
  minPods: number;
  badgeText?: string;
  accent: string;
  config: GameConfig;
}

export interface ReactionEntry {
  podId: number;
  time: number;
  playerId: number;
  timestamp: number;
}

export interface ColorMeta {
  code: number;
  name: string;
  textClass: string;
  borderClass: string;
  dotClass: string;
}

export interface RankedPlayer {
  playerId: number;
  score: number;
  hits: number;
  avgReaction: number;
  color: ColorMeta;
  rank: number;
}

const COLOR_MAP: Record<number, ColorMeta> = {
  1: { code: 1, name: 'Czerwony', textClass: 'text-red-500', borderClass: 'border-red-500', dotClass: 'bg-red-500' },
  2: { code: 2, name: 'Zielony', textClass: 'text-green-400', borderClass: 'border-green-400', dotClass: 'bg-green-400' },
  3: { code: 3, name: 'Żółty', textClass: 'text-yellow-400', borderClass: 'border-yellow-400', dotClass: 'bg-yellow-400' },
  4: { code: 4, name: 'Niebieski', textClass: 'text-blue-500', borderClass: 'border-blue-500', dotClass: 'bg-blue-500' },
  5: { code: 5, name: 'Magenta', textClass: 'text-fuchsia-400', borderClass: 'border-fuchsia-400', dotClass: 'bg-fuchsia-400' },
  6: { code: 6, name: 'Cyjan', textClass: 'text-cyan-400', borderClass: 'border-cyan-400', dotClass: 'bg-cyan-400' },
  7: { code: 7, name: 'Biały', textClass: 'text-white', borderClass: 'border-white', dotClass: 'bg-white' },
};

export function getColorMeta(code: number): ColorMeta {
  return COLOR_MAP[code & 0x07] ?? COLOR_MAP[1];
}

async function safeHaptic(style: ImpactStyle): Promise<void> {
  try {
    await Haptics.impact({ style });
  } catch {
    // Brak wsparcia haptyki w przeglądarce desktopowej
  }
}

export const GAME_PRESETS: GamePreset[] = [
  // ═══ MULTIPLAYER 2–6 GRACZY ═══
  {
    id: 'colorParty',
    name: 'Wyścig Kolorów',
    subtitle: 'Imprezowy multiplayer 2–6 graczy',
    description: 'Każdy gracz ma własny kolor! Wciśnij jak najwięcej podów w swoim kolorze przed końcem czasu.',
    icon: '🌈',
    minPlayers: 2,
    maxPlayers: 6,
    minPods: 2,
    badgeText: 'NOWOŚĆ',
    accent: 'text-emerald-400',
    config: {
      mode: MODE_COLOR_PARTY,
      podCount: 4,
      timeLim: 60,
      scoreLim: 0,
      timeout: 2000, // 2.0 s wyświetlania koloru
      delMin: 250,
      delMax: 550,
      colors: 4, // W MODE_COLOR_PARTY pole colors oznacza liczbę graczy (2..6)
      flags: FLAG_MULTIPLAYER | FLAG_MULTI_LIGHT,
    },
  },

  // ═══ SINGLEPLAYER (6 gier) ═══
  {
    id: 'reflexStrike',
    name: 'Reflex Strike',
    subtitle: 'Klasyczny trening szybkości',
    description: 'Pody zapalają się losowo bez powtórzeń. Zgaś jak najwięcej w wyznaczonym czasie.',
    icon: '⚡',
    minPlayers: 1,
    maxPlayers: 1,
    minPods: 2,
    accent: 'text-red-500',
    config: {
      mode: MODE_RANDOM,
      podCount: 6,
      timeLim: 60,
      scoreLim: 0,
      timeout: 1000,
      delMin: 200,
      delMax: 700,
      colors: 0x01,
      flags: FLAG_NO_REPEAT,
    },
  },
  {
    id: 'goNoGo',
    name: 'Go / No-Go',
    subtitle: 'Trening kontroli i uwagi',
    description: 'Uderzaj ZIELONE (+1 pkt), ignoruj CZERWONE pułapki (-2 pkt za błąd!).',
    icon: '🎯',
    minPlayers: 1,
    maxPlayers: 1,
    minPods: 2,
    accent: 'text-green-400',
    config: {
      mode: MODE_RANDOM,
      podCount: 6,
      timeLim: 60,
      scoreLim: 0,
      timeout: 1100,
      delMin: 200,
      delMax: 600,
      colors: 0x12, // Cel: Zielony(2), Pułapka: Czerwony(1)
      flags: FLAG_DECOY | FLAG_NO_REPEAT,
    },
  },
  {
    id: 'homeBase',
    name: 'Baza Sprint',
    subtitle: 'Wahadłowy trening zwinności',
    description: 'Naprzemiennie uderzaj losowy cel (zielony) i wracaj do bazy na Pod #1 (cyjan).',
    icon: '🏃',
    minPlayers: 1,
    maxPlayers: 1,
    minPods: 2,
    accent: 'text-cyan-400',
    config: {
      mode: MODE_HOME_BASE,
      podCount: 5,
      timeLim: 60,
      scoreLim: 0,
      timeout: 2500,
      delMin: 100,
      delMax: 250,
      colors: 0x62, // Cel: Zielony(2), Baza: Cyjan(6)
      flags: 0x00,
    },
  },
  {
    id: 'turboSurvival',
    name: 'Turbo Przetrwanie',
    subtitle: 'Rosnące tempo, 3 życia',
    description: 'Każde trafienie przyspiesza grę o 5%. Trzy pudła kończą rozgrywkę!',
    icon: '🔥',
    minPlayers: 1,
    maxPlayers: 1,
    minPods: 2,
    accent: 'text-fuchsia-400',
    config: {
      mode: MODE_SPEED_RAMP,
      podCount: 4,
      timeLim: 0,
      scoreLim: 3,
      timeout: 1500,
      delMin: 150,
      delMax: 500,
      colors: 0x05,
      flags: FLAG_NO_REPEAT,
    },
  },
  {
    id: 'ironMan',
    name: 'Iron Man',
    subtitle: 'Maraton celności',
    description: 'Zdobądź limit punktów bez limitu czasu. Każde pudło odejmuje 1 punkt!',
    icon: '🏋️',
    minPlayers: 1,
    maxPlayers: 1,
    minPods: 2,
    accent: 'text-yellow-400',
    config: {
      mode: MODE_RANDOM,
      podCount: 4,
      timeLim: 0,
      scoreLim: 50,
      timeout: 750,
      delMin: 150,
      delMax: 350,
      colors: 0x03,
      flags: FLAG_MISS_PENALTY | FLAG_NO_REPEAT,
    },
  },
  {
    id: 'simonSays',
    name: 'Simon Says',
    subtitle: 'Pamięć absolutna',
    description: 'Zapamiętaj rosnącą sekwencję świateł i odtwórz ją w dokładnej kolejności.',
    icon: '🧠',
    minPlayers: 1,
    maxPlayers: 1,
    minPods: 2,
    accent: 'text-blue-500',
    config: {
      mode: MODE_SEQUENCE,
      podCount: 4,
      timeLim: 0,
      scoreLim: 0,
      timeout: 1200,
      delMin: 400,
      delMax: 400,
      colors: 0x04,
      flags: 0x00,
    },
  },

  // ═══ MULTIPLAYER 1v1 (2 gry) ═══
  {
    id: 'zoneDuel',
    name: 'Strefa 1v1',
    subtitle: 'Niezależny wyścig w dwóch strefach',
    description: 'Połowa podów należy do G1 (Czerwony), połowa do G2 (Niebieski). Kto szybszy!',
    icon: '⚔️',
    minPlayers: 2,
    maxPlayers: 2,
    minPods: 4,
    accent: 'text-purple-400',
    config: {
      mode: MODE_DUEL_ZONES,
      podCount: 6,
      timeLim: 60,
      scoreLim: 0,
      timeout: 1200,
      delMin: 150,
      delMax: 500,
      colors: 0x41, // P1: Czerwony(1), P2: Niebieski(4)
      flags: FLAG_MULTIPLAYER | FLAG_NO_REPEAT,
    },
  },
  {
    id: 'whackAMole',
    name: 'Gorączka Duo',
    subtitle: 'Whack-a-Mole 2 graczy',
    description: 'Wiele podów świeci jednocześnie! Czyść pole ze swojego koloru szybciej niż rywal.',
    icon: '💥',
    minPlayers: 2,
    maxPlayers: 2,
    minPods: 4,
    accent: 'text-orange-400',
    config: {
      mode: MODE_RANDOM,
      podCount: 8,
      timeLim: 60,
      scoreLim: 0,
      timeout: 1500,
      delMin: 150,
      delMax: 450,
      colors: 0x65, // P1: Magenta(5), P2: Cyjan(6)
      flags: FLAG_MULTIPLAYER | FLAG_MULTI_LIGHT,
    },
  },
];

function createEmptyPlayerMap(): Record<number, number> {
  return { 1: 0, 2: 0, 3: 0, 4: 0, 5: 0, 6: 0 };
}

export const useGameStore = defineStore('game', () => {
  const bleStore = useBleStore();

  const isGameActive = ref(false);
  const hasFinishedGame = ref(false);
  const gameMode = ref(0);
  const gameModeName = ref('');
  const isMultiplayer = ref(false);
  const isDecoyMode = ref(false);
  const playerCount = ref(1);

  const score = ref(0);
  const playerScores = ref<Record<number, number>>(createEmptyPlayerMap());
  const playerHits = ref<Record<number, number>>(createEmptyPlayerMap());
  const hits = ref(0);
  const misses = ref(0);
  const fouls = ref(0);
  const roundsCompleted = ref(0);
  const livesLeft = ref(0);
  const maxLives = ref(0);
  const winner = ref<number>(0);
  const endedByDisconnect = ref(false);

  const reactionTimes = ref<ReactionEntry[]>([]);

  const totalGameTime = ref(0);
  const timeLeft = ref(0);
  const elapsedTime = ref(0);
  const gameStartTime = ref(0);

  let timerInterval: ReturnType<typeof setInterval> | null = null;
  let wakeLockSentinel: WakeLockSentinel | null = null;

  const lastGameSchema = ref<Uint8Array | null>(null);
  const lastGameConfig = ref<GameConfig | null>(null);

  bleStore.onUnexpectedDisconnect(() => {
    if (isGameActive.value) {
      endedByDisconnect.value = true;
      void endGame();
    }
  });

  // ═══ Gettery kolorów i rankingów ═══
  function getPlayerColorMeta(playerId: number): ColorMeta {
    if (gameMode.value === MODE_COLOR_PARTY) {
      const code = PARTY_COLOR_CODES[Math.max(0, Math.min(5, playerId - 1))];
      return getColorMeta(code);
    }
    const cfgColors = lastGameConfig.value?.colors ?? 0x41;
    return playerId === 1
      ? getColorMeta(cfgColors & 0x07)
      : getColorMeta((cfgColors >> 4) & 0x07);
  }

  const player1Color = computed<ColorMeta>(() => getPlayerColorMeta(1));
  const player2Color = computed<ColorMeta>(() => getPlayerColorMeta(2));

  const activePlayerIds = computed<number[]>(() =>
    Array.from({ length: playerCount.value }, (_, i) => i + 1)
  );

  function getPlayerAvgReaction(playerId: number): number {
    const entries = reactionTimes.value.filter((r) => r.playerId === playerId);
    if (entries.length === 0) return 0;
    return Math.round(entries.reduce((acc, r) => acc + r.time, 0) / entries.length);
  }

  const rankedPlayers = computed<RankedPlayer[]>(() => {
    const list = activePlayerIds.value.map((pid) => ({
      playerId: pid,
      score: playerScores.value[pid] ?? 0,
      hits: playerHits.value[pid] ?? 0,
      avgReaction: getPlayerAvgReaction(pid),
      color: getPlayerColorMeta(pid),
      rank: 1,
    }));

    list.sort((a, b) => {
      if (b.score !== a.score) return b.score - a.score;
      if (a.avgReaction === 0 && b.avgReaction === 0) return a.playerId - b.playerId;
      if (a.avgReaction === 0) return 1;
      if (b.avgReaction === 0) return -1;
      return a.avgReaction - b.avgReaction;
    });

    // Wspólna pozycja dla identycznego wyniku punktowego
    for (let i = 0; i < list.length; i++) {
      if (i > 0 && list[i].score === list[i - 1].score) {
        list[i].rank = list[i - 1].rank;
      } else {
        list[i].rank = i + 1;
      }
    }
    return list;
  });

  const averageReaction = computed(() => {
    if (reactionTimes.value.length === 0) return 0;
    const sum = reactionTimes.value.reduce((acc, r) => acc + r.time, 0);
    return Math.round(sum / reactionTimes.value.length);
  });

  const bestReaction = computed(() => {
    if (reactionTimes.value.length === 0) return 0;
    return reactionTimes.value.reduce((min, r) => (r.time < min ? r.time : min), Infinity);
  });

  const worstReaction = computed(() => {
    if (reactionTimes.value.length === 0) return 0;
    return reactionTimes.value.reduce((max, r) => (r.time > max ? r.time : max), 0);
  });

  const hitRatio = computed(() => {
    const total = hits.value + misses.value;
    if (total === 0) return 0;
    return Math.round((hits.value / total) * 100);
  });

  function formatMMSS(seconds: number): string {
    const t = Math.max(0, Math.floor(seconds));
    const min = Math.floor(t / 60);
    const sec = t % 60;
    return `${String(min).padStart(2, '0')}:${String(sec).padStart(2, '0')}`;
  }

  const formattedTimeLeft = computed(() => formatMMSS(timeLeft.value));
  const formattedElapsed = computed(() => formatMMSS(elapsedTime.value));

  // ═══ Budowanie 16-bajtowego Game Schema (Little-Endian) ═══
  function buildGameSchema(config: GameConfig): Uint8Array {
    const buffer = new ArrayBuffer(16);
    const view = new DataView(buffer);

    const podCount = Math.min(16, Math.max(1, Math.round(config.podCount)));
    const podsMask = (1 << podCount) - 1;
    const delMin = Math.max(0, Math.min(60000, config.delMin));
    const delMax = Math.max(delMin, Math.min(60000, config.delMax));

    view.setUint8(0, 0x11);
    view.setUint8(1, config.mode & 0xff);
    view.setUint16(2, podsMask & 0xffff, true);
    view.setUint16(4, Math.max(0, Math.min(65535, config.timeLim)), true);
    view.setUint16(6, Math.max(0, Math.min(65535, config.scoreLim)), true);
    view.setUint16(8, Math.max(0, Math.min(65535, config.timeout)), true);
    view.setUint16(10, delMin, true);
    view.setUint16(12, delMax, true);
    view.setUint8(14, config.colors & 0xff);
    view.setUint8(15, config.flags & 0xff);

    return new Uint8Array(buffer);
  }

  // ═══ Parser 9-bajtowych notyfikacji BLE v2.0 ═══
  function handleNotification(dataView: DataView): void {
    if (dataView.byteLength < 4) {
      console.warn('[Game] Zbyt krótki pakiet BLE:', dataView.byteLength);
      return;
    }

    const eventId = dataView.getUint8(0);
    const podId = dataView.getUint8(1);
    const value = dataView.getUint16(2, false);

    const hasV2 = dataView.byteLength >= 9;
    const playerId = hasV2 ? dataView.getUint8(4) : 0;
    const masterS1 = hasV2 ? dataView.getInt16(5, false) : null;
    const masterS2 = hasV2 ? dataView.getInt16(7, false) : null;

    // Synchronizuj autorytatywne wyniki z Mastera
    if (masterS1 !== null && masterS2 !== null) {
      if (gameMode.value === MODE_COLOR_PARTY) {
        if (eventId !== BLE_GAME_OVER && playerId >= 1 && playerId <= 6) {
          playerScores.value[playerId] = masterS1;
        }
        score.value = masterS2; // łączna liczba trafień
      } else {
        score.value = masterS1;
        if (isMultiplayer.value) {
          playerScores.value[1] = masterS1;
          playerScores.value[2] = masterS2;
        } else if (gameMode.value === MODE_SPEED_RAMP) {
          livesLeft.value = Math.max(0, masterS2);
        }
      }
    }

    switch (eventId) {
      case BLE_GAME_OVER: {
        winner.value = playerId;
        void safeHaptic(ImpactStyle.Heavy);
        void endGame();
        break;
      }

      case BLE_HIT: {
        hits.value++;
        if (playerId >= 1 && playerId <= 6) {
          playerHits.value[playerId] = (playerHits.value[playerId] ?? 0) + 1;
        }
        if (!hasV2) score.value++;

        reactionTimes.value.push({
          podId,
          time: value,
          playerId,
          timestamp: Date.now(),
        });
        void safeHaptic(ImpactStyle.Light);
        break;
      }

      case BLE_MISS: {
        misses.value++;
        void safeHaptic(ImpactStyle.Medium);
        break;
      }

      case BLE_ROUND_OK: {
        roundsCompleted.value = value;
        void safeHaptic(ImpactStyle.Medium);
        break;
      }

      case BLE_FOUL: {
        misses.value++;
        fouls.value++;
        void safeHaptic(ImpactStyle.Heavy);
        break;
      }

      default:
        console.warn(`[Game] Nieznany event BLE: 0x${eventId.toString(16)}`);
    }
  }

  async function acquireWakeLock(): Promise<void> {
    try {
      if ('wakeLock' in navigator) {
        wakeLockSentinel = await navigator.wakeLock.request('screen');
      }
    } catch {
      // ignoruj
    }
  }

  async function releaseWakeLock(): Promise<void> {
    if (wakeLockSentinel) {
      try {
        await wakeLockSentinel.release();
      } catch {
        // ignoruj
      }
      wakeLockSentinel = null;
    }
  }

  async function startGame(config: GameConfig, modeName = ''): Promise<void> {
    resetGameState();

    gameMode.value = config.mode;
    gameModeName.value = modeName;
    isMultiplayer.value = (config.flags & FLAG_MULTIPLAYER) !== 0;
    isDecoyMode.value = (config.flags & FLAG_DECOY) !== 0;

    if (config.mode === MODE_COLOR_PARTY) {
      playerCount.value = Math.max(2, Math.min(6, config.colors));
    } else {
      playerCount.value = isMultiplayer.value ? 2 : 1;
    }

    totalGameTime.value = config.timeLim;
    timeLeft.value = config.timeLim;
    if (config.mode === MODE_SPEED_RAMP) {
      maxLives.value = config.scoreLim > 0 ? config.scoreLim : 3;
      livesLeft.value = maxLives.value;
    }

    lastGameConfig.value = { ...config };
    const schema = buildGameSchema(config);
    lastGameSchema.value = schema;

    await bleStore.startNotifications(handleNotification);
    try {
      await bleStore.sendGameSchema(schema);
    } catch (error) {
      await bleStore.stopNotifications();
      throw error;
    }

    isGameActive.value = true;
    gameStartTime.value = Date.now();
    startTimer();
    void acquireWakeLock();
  }

  async function stopGame(): Promise<void> {
    try {
      if (bleStore.isConnected) {
        await bleStore.sendStop();
      }
    } catch (e) {
      console.error('[Game] Błąd wysyłania STOP:', e);
    }
    await endGame();
  }

  async function endGame(): Promise<void> {
    if (!isGameActive.value) return;
    isGameActive.value = false;
    hasFinishedGame.value = true;
    stopTimer();
    await releaseWakeLock();
    await bleStore.stopNotifications();
  }

  async function replayGame(): Promise<void> {
    if (lastGameConfig.value) {
      await startGame(lastGameConfig.value, gameModeName.value);
    }
  }

  function resetGameState(): void {
    hasFinishedGame.value = false;
    endedByDisconnect.value = false;
    playerCount.value = 1;
    score.value = 0;
    playerScores.value = createEmptyPlayerMap();
    playerHits.value = createEmptyPlayerMap();
    hits.value = 0;
    misses.value = 0;
    fouls.value = 0;
    roundsCompleted.value = 0;
    livesLeft.value = 0;
    maxLives.value = 0;
    winner.value = 0;
    reactionTimes.value = [];
    timeLeft.value = 0;
    elapsedTime.value = 0;
    gameStartTime.value = 0;
    stopTimer();
  }

  function startTimer(): void {
    stopTimer();
    timerInterval = setInterval(() => {
      const elapsed = Math.floor((Date.now() - gameStartTime.value) / 1000);
      elapsedTime.value = elapsed;
      if (totalGameTime.value > 0) {
        timeLeft.value = Math.max(0, totalGameTime.value - elapsed);
      }
    }, 250);
  }

  function stopTimer(): void {
    if (timerInterval !== null) {
      clearInterval(timerInterval);
      timerInterval = null;
    }
  }

  return {
    isGameActive,
    hasFinishedGame,
    gameMode,
    gameModeName,
    isMultiplayer,
    isDecoyMode,
    playerCount,
    score,
    playerScores,
    playerHits,
    hits,
    misses,
    fouls,
    roundsCompleted,
    livesLeft,
    maxLives,
    winner,
    endedByDisconnect,
    reactionTimes,
    totalGameTime,
    timeLeft,
    elapsedTime,
    gameStartTime,
    lastGameSchema,
    lastGameConfig,
    player1Color,
    player2Color,
    activePlayerIds,
    rankedPlayers,
    averageReaction,
    bestReaction,
    worstReaction,
    hitRatio,
    formattedTimeLeft,
    formattedElapsed,
    GAME_PRESETS,
    getPlayerColorMeta,
    getPlayerAvgReaction,
    buildGameSchema,
    handleNotification,
    startGame,
    stopGame,
    endGame,
    replayGame,
    resetGameState,
  };
});
