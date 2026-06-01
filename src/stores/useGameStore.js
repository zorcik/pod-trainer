/**
 * useGameStore.js — Pinia Store: Serce logiki gry PodTrainer
 *
 * Odpowiada za:
 *   - Budowanie Game Schema (16 bajtów Uint8Array) z parametrów konfiguracyjnych
 *   - Parsowanie notyfikacji BLE od Mastera (0x20/0x21/0x22)
 *   - Śledzenie wyników, czasów reakcji, stanu gry w czasie rzeczywistym
 *   - Timer odliczający czas gry (po stronie UI)
 *   - Predefiniowane scenariusze gier (z doc 05_Game_Scenarios)
 *
 * OPERACJE BITOWE (kluczowe dla poprawności):
 *   - Maska podów: (1 << podCount) - 1  →  np. 6 podów = 0x003F
 *   - Czas reakcji z BLE (big-endian): (bajt2 << 8) | bajt3
 *   - Kolory: maska 3-bitowa (bit0=R, bit1=G, bit2=B)
 *   - Multiplayer COLORS: 2 nibble'e (lo=Gracz1, hi=Gracz2)
 */

import { defineStore } from 'pinia';
import { ref, computed } from 'vue';
import { useBleStore } from './useBleStore.js';

export const useGameStore = defineStore('game', () => {
  const bleStore = useBleStore();

  // ═══════════════════════════════════════════
  // STAN REAKTYWNY
  // ═══════════════════════════════════════════

  /** Czy gra jest aktywna (trwa rozgrywka) */
  const isGameActive = ref(false);

  /** Tryb gry: 1=Random, 2=Sequence, 3=Tug of War */
  const gameMode = ref(0);

  /** Wyświetlana nazwa trybu gry */
  const gameModeName = ref('');

  /** Czy tryb multiplayer (2 graczy) */
  const isMultiplayer = ref(false);

  // --- Wyniki ---

  /** Wynik (singleplayer — ogólny licznik) */
  const score = ref(0);

  /** Wyniki graczy (multiplayer) */
  const playerScores = ref({ 1: 0, 2: 0 });

  /** Licznik trafień */
  const hits = ref(0);

  /** Licznik pudeł */
  const misses = ref(0);

  /**
   * Tablica wszystkich czasów reakcji (do statystyk).
   * Każdy element: { podId: number, time: number (ms), timestamp: number }
   */
  const reactionTimes = ref([]);

  // --- Timer ---

  /** Całkowity czas gry w sekundach (0 = bez limitu) */
  const totalGameTime = ref(0);

  /** Pozostały czas w sekundach (odliczanie w dół) */
  const timeLeft = ref(0);

  /** Upłyniony czas w sekundach (licznik w górę) */
  const elapsedTime = ref(0);

  /** Timestamp startu gry (Date.now() w ms) */
  const gameStartTime = ref(0);

  /** Referencja do interwału timera (do czyszczenia) */
  let timerInterval = null;

  // --- Konfiguracja ---

  /** Ostatni wysłany schema (do "Graj Ponownie") */
  const lastGameSchema = ref(null);

  /** Ostatnia konfiguracja gry (obiekt z parametrami) */
  const lastGameConfig = ref(null);

  // ═══════════════════════════════════════════
  // GETTERY (computed)
  // ═══════════════════════════════════════════

  /** Średni czas reakcji w ms (zaokrąglony) */
  const averageReaction = computed(() => {
    if (reactionTimes.value.length === 0) return 0;
    const sum = reactionTimes.value.reduce((acc, r) => acc + r.time, 0);
    return Math.round(sum / reactionTimes.value.length);
  });

  /** Najszybszy (najkrótszy) czas reakcji w ms */
  const bestReaction = computed(() => {
    if (reactionTimes.value.length === 0) return 0;
    return Math.min(...reactionTimes.value.map((r) => r.time));
  });

  /** Najwolniejszy (najdłuższy) czas reakcji w ms */
  const worstReaction = computed(() => {
    if (reactionTimes.value.length === 0) return 0;
    return Math.max(...reactionTimes.value.map((r) => r.time));
  });

  /**
   * Skuteczność: (trafienia / suma zdarzeń) * 100
   * Obliczana z doc 06: "suma HIT / (HIT + MISS)"
   */
  const hitRatio = computed(() => {
    const total = hits.value + misses.value;
    if (total === 0) return 0;
    return Math.round((hits.value / total) * 100);
  });

  /**
   * Sformatowany czas pozostały jako MM:SS.
   * Używany przez ActiveGameView do wyświetlenia dużego zegara.
   */
  const formattedTimeLeft = computed(() => {
    const t = Math.max(0, timeLeft.value);
    const min = Math.floor(t / 60);
    const sec = t % 60;
    return `${String(min).padStart(2, '0')}:${String(sec).padStart(2, '0')}`;
  });

  /**
   * Sformatowany czas upłyniony jako MM:SS.
   * Używany gdy gra nie ma limitu czasu (timeLim = 0).
   */
  const formattedElapsed = computed(() => {
    const t = elapsedTime.value;
    const min = Math.floor(t / 60);
    const sec = t % 60;
    return `${String(min).padStart(2, '0')}:${String(sec).padStart(2, '0')}`;
  });

  // ═══════════════════════════════════════════
  // PREDEFINIOWANE SCENARIUSZE GIER (doc 05)
  //
  // Każdy preset zawiera pełną konfigurację gry
  // oraz metadane UI (ikona, kolor, opis).
  // ═══════════════════════════════════════════

  const GAME_PRESETS = [
    {
      id: 'reflexStrike',
      name: 'Reflex Strike',
      subtitle: 'Trening szybkości',
      description: 'Pody zapalają się losowo. Zgaś je jak najszybciej!',
      icon: '⚡',
      players: 1,
      accent: 'text-red-500',
      borderAccent: 'border-red-500/30',
      bgAccent: 'bg-red-500/10',
      config: {
        mode: 1,
        podCount: 6,
        timeLim: 60,
        scoreLim: 0,
        timeout: 1000,
        delMin: 200,
        delMax: 800,
        colors: 0x01, // Czerwony
        flags: 0x00,
      },
    },
    {
      id: 'ironMan',
      name: 'Iron Man',
      subtitle: 'Maraton na przetrwanie',
      description: 'Zdobądź 100 pkt. Każde pudło kosztuje punkt!',
      icon: '🏋️',
      players: 1,
      accent: 'text-yellow-400',
      borderAccent: 'border-yellow-400/30',
      bgAccent: 'bg-yellow-400/10',
      config: {
        mode: 1,
        podCount: 4,
        timeLim: 0,
        scoreLim: 100,
        timeout: 600,
        delMin: 100,
        delMax: 300,
        colors: 0x03, // Żółty (R+G)
        flags: 0x01, // MISS_PENALTY
      },
    },
    {
      id: 'simonSays',
      name: 'Simon Says',
      subtitle: 'Pamięć absolutna',
      description: 'Zapamiętaj sekwencję i odtwórz ją bezbłędnie.',
      icon: '🧠',
      players: 1,
      accent: 'text-blue-500',
      borderAccent: 'border-blue-500/30',
      bgAccent: 'bg-blue-500/10',
      config: {
        mode: 2, // Sequence
        podCount: 4,
        timeLim: 0,
        scoreLim: 0,
        timeout: 2000,
        delMin: 500,
        delMax: 500,
        colors: 0x04, // Niebieski
        flags: 0x00,
      },
    },
    {
      id: 'colorClash',
      name: 'Color Clash',
      subtitle: 'Pojedynek 1v1',
      description: 'Rywalizacja na tym samym polu! Poluj na swój kolor.',
      icon: '🥊',
      players: 2,
      accent: 'text-purple-400',
      borderAccent: 'border-purple-400/30',
      bgAccent: 'bg-purple-400/10',
      config: {
        mode: 1,
        podCount: 8,
        timeLim: 90,
        scoreLim: 0,
        timeout: 1200,
        delMin: 300,
        delMax: 700,
        colors: 0x41, // P1=Red(1), P2=Blue(4)
        flags: 0x02, // FOUL_PENALTY
      },
    },
    {
      id: 'tugOfWar',
      name: 'Tug of War',
      subtitle: 'Przeciąganie liny',
      description: 'Kto pierwszy uderzy, przesuwa światło!',
      icon: '🤝',
      players: 2,
      accent: 'text-green-400',
      borderAccent: 'border-green-400/30',
      bgAccent: 'bg-green-400/10',
      config: {
        mode: 3, // Tug of War
        podCount: 5,
        timeLim: 0,
        scoreLim: 0,
        timeout: 0,
        delMin: 0,
        delMax: 0,
        colors: 0x21, // P1=Red(1), P2=Green(2)
        flags: 0x00,
      },
    },
    {
      id: 'whackAMole',
      name: 'Gorączka',
      subtitle: 'Whack-a-Mole Duo',
      description: 'Wiele podów na raz! Czyść pole ze swoich kolorów.',
      icon: '🔥',
      players: 2,
      accent: 'text-orange-400',
      borderAccent: 'border-orange-400/30',
      bgAccent: 'bg-orange-400/10',
      config: {
        mode: 1,
        podCount: 10,
        timeLim: 60,
        scoreLim: 0,
        timeout: 1500,
        delMin: 100,
        delMax: 400,
        colors: 0x65, // P1=Magenta(5), P2=Cyan(6)
        flags: 0x04, // MULTI_LIGHT
      },
    },
  ];

  // ═══════════════════════════════════════════
  // BUDOWANIE GAME SCHEMA (16 bajtów)
  //
  // Struktura zgodna z doc 03 (Zunifikowany Schemat Gry)
  // i doc 05 (zasada kodowania Little-Endian).
  // ═══════════════════════════════════════════

  /**
   * Zbuduj 16-bajtowy Game Schema (Uint8Array) z obiektu konfiguracyjnego.
   *
   * ╔══════════════════════════════════════════════════════════════╗
   * ║  OPERACJE BITOWE — maska podów:                             ║
   * ║                                                              ║
   * ║  podCount podów (od ID 1) → ustawiamy bity 0..(podCount-1)  ║
   * ║  Wzór: (1 << podCount) - 1                                  ║
   * ║                                                              ║
   * ║  Przykład: 6 podów → (1 << 6) - 1 = 0b00111111 = 0x3F      ║
   * ║  To oznacza: bity 0,1,2,3,4,5 ustawione = Pod ID 1-6       ║
   * ╚══════════════════════════════════════════════════════════════╝
   *
   * Wszystkie uint16_t zapisane LITTLE-ENDIAN (DataView z littleEndian=true),
   * ponieważ ESP32 jest procesorem little-endian.
   *
   * @param {Object} config — Parametry gry
   * @param {number} config.mode — Tryb (1/2/3)
   * @param {number} config.podCount — Liczba podów (3-16)
   * @param {number} config.timeLim — Limit czasu w sekundach (0=brak)
   * @param {number} config.scoreLim — Limit punktów (0=brak)
   * @param {number} config.timeout — Czas świecenia poda w ms
   * @param {number} config.delMin — Min. przerwa między zapaleniami w ms
   * @param {number} config.delMax — Max. przerwa między zapaleniami w ms
   * @param {number} config.colors — Maska kolorów (1 bajt)
   * @param {number} config.flags — Flagi modyfikatorów (1 bajt)
   * @returns {Uint8Array} 16-bajtowa tablica gotowa do wysłania przez BLE
   */
  function buildGameSchema(config) {
    const buffer = new ArrayBuffer(16);
    const view = new DataView(buffer);

    // Bajt 0: CMD_ID = 0x11 (Start gry)
    view.setUint8(0, 0x11);

    // Bajt 1: MODE (1=Random Strike, 2=Sequence, 3=Tug of War)
    view.setUint8(1, config.mode);

    // Bajty 2-3: PODS — maska bitowa aktywnych podów
    //
    // Operacja bitowa: (1 << N) - 1 tworzy maskę z N najniższymi bitami
    //   1 << 6  = 0b01000000 = 64
    //   64 - 1  = 0b00111111 = 63 = 0x3F
    // Wynik: bity 0-5 ustawione → Pod ID 1 do 6
    const podsMask = (1 << config.podCount) - 1;
    view.setUint16(2, podsMask, true); // true = little-endian

    // Bajty 4-5: TIME_LIM — czas gry w sekundach (LE)
    view.setUint16(4, config.timeLim, true);

    // Bajty 6-7: SCORE_LIM — limit punktów (LE)
    view.setUint16(6, config.scoreLim, true);

    // Bajty 8-9: TIMEOUT — czas świecenia poda w ms (LE)
    view.setUint16(8, config.timeout, true);

    // Bajty 10-11: DEL_MIN — minimalna przerwa w ms (LE)
    view.setUint16(10, config.delMin, true);

    // Bajty 12-13: DEL_MAX — maksymalna przerwa w ms (LE)
    view.setUint16(12, config.delMax, true);

    // Bajt 14: COLORS — maska kolorów
    //   Singleplayer: wartość 1-7 (3-bitowa maska RGB)
    //   Multiplayer:  2 nibble'e — dolny=Gracz1, górny=Gracz2
    //   np. 0x41 → Gracz1=0x1(Red), Gracz2=0x4(Blue)
    view.setUint8(14, config.colors);

    // Bajt 15: FLAGS — modyfikatory gry
    //   Bit 0 = MISS_PENALTY (pudło odejmuje punkt)
    //   Bit 1 = FOUL_PENALTY (cudzego koloru odejmuje punkt)
    //   Bit 2 = MULTI_LIGHT  (wiele podów świeci jednocześnie)
    view.setUint8(15, config.flags);

    return new Uint8Array(buffer);
  }

  // ═══════════════════════════════════════════
  // PARSER NOTYFIKACJI BLE
  //
  // Format notyfikacji od Mastera (4 bajty, doc 03):
  //   [0x20, 0x00, 0x00, 0x00]          → Game Over
  //   [0x21, POD_ID, TIME_H, TIME_L]    → Hit
  //   [0x22, POD_ID, 0x00, 0x00]        → Miss
  // ═══════════════════════════════════════════

  /**
   * Parsuj notyfikację BLE od Mastera i zaktualizuj stan gry.
   *
   * ╔══════════════════════════════════════════════════════════════╗
   * ║  OPERACJA BITOWA — składanie czasu reakcji (big-endian):     ║
   * ║                                                              ║
   * ║  Bajt 2 = TIME_H (starszy bajt),  Bajt 3 = TIME_L (młodszy) ║
   * ║                                                              ║
   * ║  reactionTime = (TIME_H << 8) | TIME_L                      ║
   * ║                                                              ║
   * ║  << 8 : przesuwa TIME_H o 8 bitów w lewo (mnoży przez 256)  ║
   * ║  |    : operator OR łączy z TIME_L (wypełnia dolne 8 bitów)  ║
   * ║                                                              ║
   * ║  Przykład: TIME_H=0x01, TIME_L=0xF4                         ║
   * ║    (0x01 << 8) | 0xF4 = 0x0100 | 0xF4 = 0x01F4 = 500 ms    ║
   * ╚══════════════════════════════════════════════════════════════╝
   *
   * UWAGA: To jest BIG-ENDIAN — odwrotnie niż Game Schema (little-endian)!
   * Master koduje czas reakcji w notyfikacjach jako [TIME_H, TIME_L].
   *
   * @param {DataView} dataView — Surowe 4 bajty notyfikacji BLE
   */
  function handleNotification(dataView) {
    const eventId = dataView.getUint8(0);

    switch (eventId) {
      case 0x20: {
        // ═══ GAME OVER ═══
        // Master sygnalizuje koniec gry (limit czasu/punktów osiągnięty)
        console.log('[Game] Notyfikacja: Game Over');
        endGame();
        break;
      }

      case 0x21: {
        // ═══ HIT (Trafienie) ═══
        const podId = dataView.getUint8(1);

        // Składanie 16-bitowego czasu reakcji z dwóch bajtów big-endian:
        //
        //   bajt 2 = TIME_H (starszy bajt, np. 0x01)
        //   bajt 3 = TIME_L (młodszy bajt, np. 0xF4)
        //
        //   TIME_H << 8  →  0x01 przesuwa się na pozycję 0x0100 (256 dziesiętnie)
        //   | TIME_L      →  0x0100 | 0xF4 = 0x01F4 (500 dziesiętnie)
        //
        //   Wynik: 500 ms czasu reakcji
        const timeH = dataView.getUint8(2);
        const timeL = dataView.getUint8(3);
        const reactionTime = (timeH << 8) | timeL;

        console.log(
          `[Game] HIT: pod=${podId}, reakcja=${reactionTime}ms ` +
            `(0x${timeH.toString(16).padStart(2, '0')}${timeL.toString(16).padStart(2, '0')})`
        );

        // Aktualizuj stan
        hits.value++;
        score.value++;
        reactionTimes.value.push({
          podId,
          time: reactionTime,
          timestamp: Date.now(),
        });
        break;
      }

      case 0x22: {
        // ═══ MISS (Pudło) ═══
        const podId = dataView.getUint8(1);
        console.log(`[Game] MISS: pod=${podId}`);
        misses.value++;
        break;
      }

      default:
        console.warn(
          `[Game] Nieznany event: 0x${eventId.toString(16).padStart(2, '0')}`
        );
    }
  }

  // ═══════════════════════════════════════════
  // ZARZĄDZANIE CYKLEM ŻYCIA GRY
  // ═══════════════════════════════════════════

  /**
   * Rozpocznij grę: zbuduj schema, wyślij do Mastera, uruchom timer.
   *
   * @param {Object} config — Konfiguracja gry (z presetu lub zmodyfikowana)
   * @param {string} modeName — Nazwa trybu gry (do wyświetlenia w UI)
   */
  async function startGame(config, modeName = '') {
    // Reset stanu z poprzedniej gry
    resetGameState();

    // Zapamiętaj parametry
    gameMode.value = config.mode;
    gameModeName.value = modeName;

    // Sprawdź czy multiplayer: górny nibble COLORS niezerowy
    // Operacja bitowa: (colors & 0xF0) maskuje górne 4 bity
    isMultiplayer.value = (config.colors & 0xf0) !== 0;

    totalGameTime.value = config.timeLim;
    timeLeft.value = config.timeLim;
    lastGameConfig.value = { ...config };

    // Zbuduj 16-bajtowy Game Schema
    const schema = buildGameSchema(config);
    lastGameSchema.value = schema;

    // Uruchom nasłuchiwanie notyfikacji BLE PRZED wysłaniem schematu
    // (żeby nie przegapić pierwszego eventu)
    await bleStore.startNotifications(handleNotification);

    // Wyślij Game Schema do Mastera (CMD 0x11 = Start)
    await bleStore.sendGameSchema(schema);

    // Aktywuj grę
    isGameActive.value = true;
    gameStartTime.value = Date.now();

    // Uruchom timer UI
    startTimer();

    console.log('[Game] Gra uruchomiona:', modeName, config);
  }

  /**
   * Zatrzymaj grę ręcznie (przycisk STOP w UI).
   * Wysyła komendę 0x12 do Mastera, kończy grę po stronie UI.
   */
  async function stopGame() {
    try {
      await bleStore.sendStop();
    } catch (e) {
      console.error('[Game] Błąd wysyłania STOP:', e);
    }
    endGame();
  }

  /**
   * Zakończ grę (wywołane przez Game Over z Mastera lub ręczny STOP).
   * Zatrzymuje timer i notyfikacje. Nie resetuje wyników (potrzebne w ResultsView).
   */
  function endGame() {
    isGameActive.value = false;
    stopTimer();

    try {
      bleStore.stopNotifications();
    } catch (_e) {
      /* ignoruj */
    }

    console.log(
      `[Game] Zakończono. Wynik: ${score.value}, ` +
        `Trafienia: ${hits.value}, Pudła: ${misses.value}`
    );
  }

  /**
   * Powtórz ostatnią grę z tymi samymi parametrami ("Graj Ponownie").
   */
  async function replayGame() {
    if (lastGameConfig.value) {
      await startGame(lastGameConfig.value, gameModeName.value);
    }
  }

  /**
   * Reset stanu gry do wartości początkowych.
   * Wywoływane przed każdą nową grą.
   */
  function resetGameState() {
    score.value = 0;
    playerScores.value = { 1: 0, 2: 0 };
    hits.value = 0;
    misses.value = 0;
    reactionTimes.value = [];
    timeLeft.value = 0;
    elapsedTime.value = 0;
    gameStartTime.value = 0;
    stopTimer();
  }

  // ═══════════════════════════════════════════
  // TIMER UI
  //
  // Timer działa po stronie UI (telefonu), zsynchronizowany ze startem
  // na Masterze. Aktualizacja co 250ms dla płynności animacji.
  // ═══════════════════════════════════════════

  function startTimer() {
    stopTimer();
    timerInterval = setInterval(() => {
      const elapsed = Math.floor((Date.now() - gameStartTime.value) / 1000);
      elapsedTime.value = elapsed;

      if (totalGameTime.value > 0) {
        // Tryb z limitem czasu — odliczaj w dół
        timeLeft.value = Math.max(0, totalGameTime.value - elapsed);
      }
    }, 250); // 4× na sekundę dla płynnej aktualizacji zegara
  }

  function stopTimer() {
    if (timerInterval) {
      clearInterval(timerInterval);
      timerInterval = null;
    }
  }

  return {
    // Stan
    isGameActive,
    gameMode,
    gameModeName,
    isMultiplayer,
    score,
    playerScores,
    hits,
    misses,
    reactionTimes,
    totalGameTime,
    timeLeft,
    elapsedTime,
    gameStartTime,
    lastGameSchema,
    lastGameConfig,
    // Gettery
    averageReaction,
    bestReaction,
    worstReaction,
    hitRatio,
    formattedTimeLeft,
    formattedElapsed,
    // Stałe
    GAME_PRESETS,
    // Metody
    buildGameSchema,
    handleNotification,
    startGame,
    stopGame,
    endGame,
    replayGame,
    resetGameState,
  };
});
