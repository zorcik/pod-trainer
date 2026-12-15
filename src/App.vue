<script setup lang="ts">
import { computed, onMounted, onUnmounted } from 'vue';
import { useRouter, useRoute } from 'vue-router';
import { App as CapApp } from '@capacitor/app';
import type { PluginListenerHandle } from '@capacitor/core';
import { useBleStore } from './stores/useBleStore';
import { useGameStore } from './stores/useGameStore';
import { Squares2X2Icon, LinkIcon } from '@heroicons/vue/24/outline';

const router = useRouter();
const route = useRoute();
const bleStore = useBleStore();
const gameStore = useGameStore();

const showNavigation = computed(() => {
  return !gameStore.isGameActive && route.name !== 'play' && route.name !== 'results';
});

function goto(path: string): void {
  router.push(path);
}

let backListener: PluginListenerHandle | null = null;

onMounted(async () => {
  try {
    backListener = await CapApp.addListener('backButton', async ({ canGoBack }) => {
      if (gameStore.isGameActive) {
        await gameStore.stopGame();
        return;
      }
      if (route.name === 'results') {
        gameStore.resetGameState();
        router.replace('/');
        return;
      }
      if (canGoBack && route.name !== 'dashboard') {
        router.back();
      }
    });
  } catch {
    // Brak natywnego listenera w przeglądarce desktopowej
  }
});

onUnmounted(() => {
  backListener?.remove();
});
</script>

<template>
  <div class="flex flex-col min-h-screen bg-base-100 text-base-content">
    <header
      v-if="showNavigation"
      class="sticky top-0 z-40 bg-base-200/90 backdrop-blur-lg border-b border-base-300 pt-safe"
    >
      <div class="flex items-center justify-between px-5 h-14">
        <h1 class="text-lg font-extrabold tracking-tight bg-gradient-to-r from-primary to-accent bg-clip-text text-transparent">
          PodTrainer
        </h1>

        <button
          class="flex items-center gap-2 hover:opacity-100 transition-opacity"
          @click="goto('/settings')"
        >
          <span
            class="w-2.5 h-2.5 rounded-full ring-2 ring-offset-1 ring-offset-base-200 transition-colors"
            :class="bleStore.isConnected
              ? 'bg-success ring-success/40'
              : 'bg-error ring-error/40 animate-pulse'"
          ></span>
          <span class="text-xs font-medium opacity-70">
            {{ bleStore.isConnected ? `${bleStore.deviceName} (${bleStore.configuredPodCount})` : 'Offline' }}
          </span>
        </button>
      </div>
    </header>

    <main
      class="flex-1 overflow-y-auto"
      :class="showNavigation ? 'pb-20' : ''"
    >
      <RouterView />
    </main>

    <nav
      v-if="showNavigation"
      class="fixed bottom-0 inset-x-0 z-50 bg-base-200/90 backdrop-blur-lg border-t border-base-300 pb-safe"
    >
      <div class="flex justify-around items-center h-16">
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
