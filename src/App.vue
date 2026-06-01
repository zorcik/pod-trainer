<script setup>
import { useRouter, useRoute } from 'vue-router';
import { computed } from 'vue';
import { useBleStore } from './stores/useBleStore.js';
import { useGameStore } from './stores/useGameStore.js';
import {
  Squares2X2Icon,
  LinkIcon,
} from '@heroicons/vue/24/outline';

const router = useRouter();
const route = useRoute();
const bleStore = useBleStore();
const gameStore = useGameStore();

/**
 * Nawigacja główna jest ukryta podczas aktywnej gry i na ekranie wyników.
 * Pełne focus na rozgrywce bez rozpraszaczy (doc 06).
 */
const showNavigation = computed(() => {
  return !gameStore.isGameActive && route.name !== 'play' && route.name !== 'results';
});

function goto(path) {
  router.push(path);
}
</script>

<template>
  <!-- Root container: pełna wysokość ekranu, dark theme -->
  <div class="flex flex-col min-h-screen bg-base-100 text-base-content">

    <!-- ═══ Top Header Bar ═══ -->
    <header
      v-if="showNavigation"
      class="sticky top-0 z-40 bg-base-200/90 backdrop-blur-lg border-b border-base-300 pt-safe"
    >
      <div class="flex items-center justify-between px-5 h-14">
        <!-- Logo / tytuł -->
        <h1 class="text-lg font-extrabold tracking-tight bg-gradient-to-r from-primary to-accent bg-clip-text text-transparent">
          PodTrainer
        </h1>

        <!-- Status BLE: kropka + tekst -->
        <div class="flex items-center gap-2">
          <span
            class="w-2.5 h-2.5 rounded-full ring-2 ring-offset-1 ring-offset-base-200 transition-colors"
            :class="bleStore.isConnected
              ? 'bg-success ring-success/40'
              : 'bg-error ring-error/40 animate-pulse'"
          ></span>
          <span class="text-xs font-medium opacity-60">
            {{ bleStore.isConnected ? bleStore.deviceName : 'Offline' }}
          </span>
        </div>
      </div>
    </header>

    <!-- ═══ Router View (main content area) ═══ -->
    <main
      class="flex-1 overflow-y-auto"
      :class="showNavigation ? 'pb-20' : ''"
    >
      <RouterView />
    </main>

    <!-- ═══ Bottom Tab Navigation ═══ -->
    <nav
      v-if="showNavigation"
      class="fixed bottom-0 inset-x-0 z-50 bg-base-200/90 backdrop-blur-lg border-t border-base-300 pb-safe"
    >
      <div class="flex justify-around items-center h-16">
        <!-- Tab: Gry (Dashboard) -->
        <button
          id="tab-dashboard"
          class="flex flex-col items-center gap-0.5 p-2 transition-all duration-200"
          :class="route.name === 'dashboard'
            ? 'text-primary scale-105'
            : 'text-base-content/40 hover:text-base-content/60'"
          @click="goto('/')"
        >
          <Squares2X2Icon class="h-6 w-6" />
          <span class="text-[10px] font-semibold tracking-wide">GRY</span>
        </button>

        <!-- Tab: Połączenie (Setup) -->
        <button
          id="tab-settings"
          class="flex flex-col items-center gap-0.5 p-2 transition-all duration-200"
          :class="route.name === 'settings'
            ? 'text-primary scale-105'
            : 'text-base-content/40 hover:text-base-content/60'"
          @click="goto('/settings')"
        >
          <LinkIcon class="h-6 w-6" />
          <span class="text-[10px] font-semibold tracking-wide">POŁĄCZENIE</span>
        </button>
      </div>
    </nav>
  </div>
</template>
